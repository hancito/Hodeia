// Unit tests for ModelDownloader (two files as one download, installed
// together, resumed), its catalog, and the settings around it.

#include "configmanager.h"
#include "helpers.h"
#include "modeldownloader.h"

#include <QCryptographicHash>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

class TestModelDownloader : public QObject {
  Q_OBJECT

  QTcpServer m_server;
  std::unique_ptr<QTemporaryDir> m_dir;
  QByteArray m_model, m_mmproj;
  QStringList m_requests;  // "<file>@<offset>"
  QString m_errorFor;      // this file answers 503
  QString m_hangFor;       // this one sends 1000 bytes and stays open

  QString staging() const { return m_dir->path() + "/Downloads"; }
  QString summarizers() const { return m_dir->path() + "/Summarizers"; }
  QString staged(const QString &f) const { return staging() + "/Tiny/" + f; }
  QString final(const QString &f) const { return summarizers() + "/Tiny/" + f; }

  ModelCatalog::Model model() const {
    const QString base =
        QStringLiteral("http://127.0.0.1:%1/").arg(m_server.serverPort());
    const auto sha = [](const QByteArray &b) {
      return QCryptographicHash::hash(b, QCryptographicHash::Sha256).toHex();
    };
    return {"Tiny",
            {{"tiny.gguf", QUrl(base + "tiny.gguf"), m_model.size(), sha(m_model)},
             {"mmproj.gguf", QUrl(base + "mmproj.gguf"), m_mmproj.size(),
              sha(m_mmproj)}}};
  }
  std::unique_ptr<ModelDownloader> make(const ModelCatalog::Model &m) const {
    return std::make_unique<ModelDownloader>(m, staging(), summarizers());
  }

  static void write(const QString &file, const QByteArray &data) {
    QVERIFY(QDir().mkpath(QFileInfo(file).path()));
    QFile f(file);
    QVERIFY(f.open(QIODevice::WriteOnly));
    QCOMPARE(f.write(data), data.size());
  }
  static QByteArray read(const QString &file) {
    QFile f(file);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<absent>");
  }

  // Run to the end: "" = installed, else the error.
  static QString run(ModelDownloader &d) {
    QSignalSpy ok(&d, &ModelDownloader::installed);
    QSignalSpy bad(&d, &ModelDownloader::failed);
    d.download();
    if (!QTest::qWaitFor([&]() { return ok.size() + bad.size() > 0; }, 10000))
      return "timeout";
    QTest::qWait(20);
    if (ok.size() + bad.size() != 1 || d.downloading())
      return "more than one end";
    return ok.isEmpty() ? bad[0][0].toString() : QString();
  }

  void checkInstalled(const ModelDownloader &d) {
    QVERIFY(d.isInstalled() && !d.resumable() && !d.downloading());
    QCOMPARE(d.progress(), 1.0);
    QVERIFY(read(final("tiny.gguf")) == m_model);
    QVERIFY(read(final("mmproj.gguf")) == m_mmproj);
    QVERIFY(!QDir(staging() + "/Tiny").exists());
  }

private slots:
  void initTestCase();
  void init();
  void catalog();
  void installs();
  void oneProgress();
  void secondFails();
  void wrongHash();
  void pausedAndResumed();
  void resumedByAnotherInstance();
  void canceled();
  void cancelsResumable();
  void keepsInstalledFiles();
  void replacesWrongSize();
  void cannotInstall();
  void installsTheGgufLast();
  void progressOfAResume();
  void stagedAndInstalledLeftovers();
  void diskFull();
  void locked();
  void cannotWrite();
  void deletedFromSlot();
  void promptSetting();
  void localBackend();
  void selectedWithoutRestart();
  void offeredOnlyWithoutLocalModel();
};

void TestModelDownloader::initTestCase() {
  QStandardPaths::setTestModeEnabled(true);
  QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
      .removeRecursively();
  for (int i = 0; m_model.size() < 800000; ++i)
    m_model += QByteArray::number(i);
  m_mmproj = m_model.mid(1234, 300000);
  QVERIFY(m_server.listen(QHostAddress::LocalHost));
  connect(&m_server, &QTcpServer::newConnection, this, [this]() {
    QTcpSocket *s = m_server.nextPendingConnection();
    connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
    connect(s, &QTcpSocket::readyRead, s, [this, s]() {
      const QString head = QString::fromLatin1(s->readAll());
      if (!head.contains("\r\n\r\n"))
        return;
      const QString file = head.section(' ', 1, 1).mid(1);
      static const QRegularExpression re(
          "\r\nrange: bytes=(\\d+)-", QRegularExpression::CaseInsensitiveOption);
      const qint64 from = re.match(head).captured(1).toLongLong();
      m_requests << QStringLiteral("%1@%2").arg(file).arg(from);
      if (file == m_errorFor) {
        s->write("HTTP/1.1 503 No\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        s->disconnectFromHost();
        return;
      }
      const QByteArray all = file == "tiny.gguf" ? m_model : m_mmproj;
      const QByteArray body = all.mid(from);
      QByteArray h = from > 0 ? "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " +
                                    QByteArray::number(from) + "-" +
                                    QByteArray::number(all.size() - 1) + "/" +
                                    QByteArray::number(all.size()) + "\r\n"
                              : QByteArray("HTTP/1.1 200 OK\r\n");
      s->write(h + "Content-Length: " + QByteArray::number(body.size()) +
               "\r\nConnection: close\r\n\r\n");
      if (file == m_hangFor) {
        s->write(body.left(1000));
        return;
      }
      s->write(body);
      s->disconnectFromHost();
    });
  });
}

void TestModelDownloader::init() {
  m_dir = std::make_unique<QTemporaryDir>();
  m_requests.clear();
  m_errorFor.clear();
  m_hangFor.clear();
}

void TestModelDownloader::catalog() {
  const auto m = ModelCatalog::defaultModel();
  QCOMPARE(m.files.size(), 2);
  QCOMPARE(m.size(), 766119008);
  for (const auto &f : m.files) {
    QCOMPARE(f.sha256.size(), 64);
    QCOMPARE(f.sha256, QByteArray::fromHex(f.sha256).toHex());
    QVERIFY(f.url.isValid() && f.url.scheme() == "https");
    QCOMPARE(f.url.fileName(), f.name);
  }
  // The GGUF first: it is installed last (see ModelDownloader::install()).
  QVERIFY(!m.files[0].name.contains("mmproj"));
  QVERIFY(m.files[1].name.contains("mmproj"));
}

void TestModelDownloader::installs() {
  auto d = make(model());
  QCOMPARE(d->name(), "Tiny");
  QCOMPARE(d->totalBytes(), double(m_model.size() + m_mmproj.size()));
  QVERIFY(!d->isInstalled() && !d->resumable());
  QCOMPARE(d->progress(), 0.0);
  QCOMPARE(run(*d), QString());
  checkInstalled(*d);
  QCOMPARE(m_requests, (QStringList{"tiny.gguf@0", "mmproj.gguf@0"}));
  // Again: nothing to download.
  QCOMPARE(run(*d), QString());
  checkInstalled(*d);
  QCOMPARE(m_requests.size(), 2);
}

void TestModelDownloader::oneProgress() {
  auto d = make(model());
  double last = 0;
  bool increasing = true;
  bool seenBetween = false;
  connect(d.get(), &ModelDownloader::progressChanged, this, [&]() {
    increasing = increasing && d->progress() >= last && d->progress() <= 1.0;
    last = d->progress();
    seenBetween = seenBetween || (last > 0.7 && last < 1.0);
    // Never half a model in the list.
    if (d->downloading())
      increasing = increasing && !QDir(summarizers() + "/Tiny").exists();
  });
  QCOMPARE(run(*d), QString());
  QVERIFY(increasing && seenBetween);
  QCOMPARE(last, 1.0);
}

void TestModelDownloader::secondFails() {
  m_errorFor = "mmproj.gguf";
  auto d = make(model());
  QVERIFY(run(*d).contains("failed"));
  QVERIFY(!QDir(summarizers() + "/Tiny").exists());
  QVERIFY(!d->isInstalled() && d->resumable());
  m_errorFor.clear();
  QCOMPARE(run(*d), QString());
  checkInstalled(*d);
  // The model was not downloaded twice.
  QCOMPARE(m_requests.filter("tiny.gguf").size(), 1);
}

void TestModelDownloader::wrongHash() {
  auto m = model();
  m.files[1].sha256 = QByteArray(64, '0');
  auto d = make(m);
  QVERIFY(run(*d).contains("not the expected"));
  QVERIFY(!QDir(summarizers() + "/Tiny").exists());
}

void TestModelDownloader::pausedAndResumed() {
  m_hangFor = "mmproj.gguf";
  auto d = make(model());
  QSignalSpy bad(d.get(), &ModelDownloader::failed);
  QSignalSpy changed(d.get(), &ModelDownloader::changed);
  d->download();
  QVERIFY(d->downloading() && !d->resumable());
  QCOMPARE(changed.size(), 1);
  d->download(); // ignored
  const double expected = double(m_model.size() + 1000) / d->totalBytes();
  QTRY_COMPARE(d->progress(), expected);
  d->pause();
  QVERIFY(!d->downloading() && d->resumable());
  QCOMPARE(changed.size(), 2);
  QCOMPARE(d->progress(), expected);
  QCOMPARE(bad.size(), 0);
  m_hangFor.clear();
  QCOMPARE(run(*d), QString());
  checkInstalled(*d);
  QCOMPARE(m_requests,
           (QStringList{"tiny.gguf@0", "mmproj.gguf@0", "mmproj.gguf@1000"}));
}

void TestModelDownloader::resumedByAnotherInstance() {
  // The app is closed during the download, then started again.
  m_hangFor = "tiny.gguf";
  {
    auto d = make(model());
    d->download();
    QTRY_COMPARE(d->progress(), 1000 / d->totalBytes());
  }
  m_hangFor.clear();
  auto d = make(model());
  QVERIFY(d->resumable() && !d->downloading());
  QCOMPARE(d->progress(), 1000 / d->totalBytes());
  QCOMPARE(run(*d), QString());
  checkInstalled(*d);
  QCOMPARE(m_requests,
           (QStringList{"tiny.gguf@0", "tiny.gguf@1000", "mmproj.gguf@0"}));
}

void TestModelDownloader::canceled() {
  m_hangFor = "mmproj.gguf";
  auto d = make(model());
  QSignalSpy bad(d.get(), &ModelDownloader::failed);
  d->download();
  QTRY_COMPARE(m_requests.size(), 2);
  d->cancel();
  QVERIFY(!d->downloading() && !d->resumable());
  QCOMPARE(d->progress(), 0.0);
  QCOMPARE(bad.size(), 0);
  QVERIFY(!QDir(staging() + "/Tiny").exists());
  QVERIFY(!QDir(summarizers() + "/Tiny").exists());
  m_hangFor.clear();
  QCOMPARE(run(*d), QString());
  checkInstalled(*d);
}

void TestModelDownloader::cancelsResumable() {
  write(staged("tiny.gguf.part"), m_model.left(1000));
  auto d = make(model());
  QVERIFY(d->resumable());
  d->cancel();
  QVERIFY(!d->resumable() && !QDir(staging() + "/Tiny").exists());
  // Nothing left: no folder created just to lock it.
  d->cancel();
  QVERIFY(!QDir(staging() + "/Tiny").exists());
}

void TestModelDownloader::keepsInstalledFiles() {
  // The user of an older version has the model, not its mmproj.
  write(final("tiny.gguf"), m_model);
  write(final("notes.txt"), "mine");
  auto d = make(model());
  QVERIFY(!d->isInstalled() && !d->resumable());
  QCOMPARE(run(*d), QString());
  checkInstalled(*d);
  QCOMPARE(read(final("notes.txt")), QByteArray("mine"));
  QCOMPARE(m_requests, QStringList{"mmproj.gguf@0"});
}

void TestModelDownloader::replacesWrongSize() {
  write(final("tiny.gguf"), m_model.left(10)); // truncated copy
  auto d = make(model());
  QVERIFY(!d->isInstalled());
  QCOMPARE(run(*d), QString());
  checkInstalled(*d);
}

void TestModelDownloader::cannotInstall() {
  // A folder where the GGUF goes; the verified files stay staged.
  QVERIFY(QDir().mkpath(final("tiny.gguf")));
  auto d = make(model());
  QVERIFY(run(*d).contains("Cannot write the file"));
  QVERIFY(d->resumable());
  QVERIFY(QDir().rmdir(final("tiny.gguf")));
  QCOMPARE(run(*d), QString());
  checkInstalled(*d);
  QCOMPARE(m_requests.size(), 2); // not downloaded again
}

void TestModelDownloader::installsTheGgufLast() {
  // The mmproj cannot be installed: no model without it in the list.
  QVERIFY(QDir().mkpath(final("mmproj.gguf")));
  auto d = make(model());
  QVERIFY(run(*d).contains("Cannot write the file"));
  QVERIFY(!QFile::exists(final("tiny.gguf")));
  QVERIFY(QDir().rmdir(final("mmproj.gguf")));
  QCOMPARE(run(*d), QString());
  checkInstalled(*d);
}

void TestModelDownloader::progressOfAResume() {
  // The bytes of the .part count once.
  write(staged("tiny.gguf.part"), m_model.left(5000));
  m_hangFor = "tiny.gguf";
  auto d = make(model());
  d->download();
  QTRY_COMPARE(d->progress(), 6000 / d->totalBytes());
  d->pause();
  QCOMPARE(d->progress(), 6000 / d->totalBytes());
}

void TestModelDownloader::stagedAndInstalledLeftovers() {
  write(final("tiny.gguf"), m_model);
  write(final("mmproj.gguf"), m_mmproj);
  write(staged("tiny.gguf.part"), m_model.left(10));
  auto d = make(model());
  QVERIFY(d->isInstalled() && !d->resumable());
  QCOMPARE(run(*d), QString());
  checkInstalled(*d);
  QVERIFY(m_requests.isEmpty());
}

void TestModelDownloader::diskFull() {
  // Only the second file is too big: refused before the first one.
  auto m = model();
  m.files[1].size = qint64(1) << 60;
  auto d = make(m);
  QVERIFY(run(*d).contains("disk space"));
  QVERIFY(m_requests.isEmpty());
}

void TestModelDownloader::locked() {
  m_hangFor = "tiny.gguf";
  auto first = make(model());
  first->download();
  QTRY_COMPARE(first->progress(), 1000 / first->totalBytes());
  auto second = make(model());
  QVERIFY(run(*second).contains("another HodeIA"));
  second->cancel(); // must not delete the first one's files
  QVERIFY(first->downloading());
  QVERIFY(QFile::exists(staged("tiny.gguf.part")));
  first->pause();
  QCOMPARE(FileDownloader::partialSize(staged("tiny.gguf")), 1000);
  m_hangFor.clear();
  QCOMPARE(run(*second), QString());
  checkInstalled(*second);
}

void TestModelDownloader::cannotWrite() {
  write(staging(), "a file");
  auto d = make(model());
  QVERIFY(run(*d).contains("Cannot write in the folder"));
}

void TestModelDownloader::deletedFromSlot() {
  // Paused or canceled between the two files.
  for (const bool cancel : {false, true}) {
    init();
    auto d = make(model());
    QSignalSpy bad(d.get(), &ModelDownloader::failed);
    QSignalSpy ok(d.get(), &ModelDownloader::installed);
    connect(d.get(), &ModelDownloader::progressChanged, this, [&, done = false]() mutable {
      if (done || !d->downloading() || d->progress() < 0.6)
        return;
      done = true;
      cancel ? d->cancel() : d->pause();
    });
    d->download();
    QTRY_VERIFY(!d->downloading());
    QTest::qWait(100);
    QVERIFY(!d->downloading());
    QCOMPARE(bad.size() + ok.size(), 0);
    QCOMPARE(d->resumable(), !cancel);
    QVERIFY(!QDir(summarizers() + "/Tiny").exists());
    QCOMPARE(run(*d), QString());
    checkInstalled(*d);
  }
}

void TestModelDownloader::promptSetting() {
  {
    ConfigManager c;
    QVERIFY(!c.modelPromptDismissed());
    QSignalSpy spy(&c, &ConfigManager::modelPromptDismissedChanged);
    c.setModelPromptDismissed(true);
    c.setModelPromptDismissed(true);
    QCOMPARE(spy.size(), 1);
  }
  ConfigManager c;
  QVERIFY(c.modelPromptDismissed());
  c.setModelPromptDismissed(false);
}

void TestModelDownloader::localBackend() {
  ConfigManager c;
  QVERIFY(c.activeBackendIsLocal());
  c.setBackend("Remote", "http://127.0.0.1:1/v1", "");
  c.setAgentBackend("Agent", "claude", "");
  c.setActiveBackend("Remote");
  QVERIFY(!c.activeBackendIsLocal());
  c.setActiveBackend("Agent");
  QVERIFY(!c.activeBackendIsLocal());
  c.setActiveBackend("gone");
  QVERIFY(c.activeBackendIsLocal());
  c.removeBackend("Remote");
  c.removeBackend("Agent");
  c.setActiveBackend("Llama.cpp");
}

void TestModelDownloader::selectedWithoutRestart() {
  ConfigManager c;
  QDir(c.summarizersPath()).removeRecursively();
  c.setActiveModel("");
  Helpers helpers(&c);
  QVERIFY(helpers.localModelList().isEmpty());
  QSignalSpy checked(&helpers, &Helpers::modelsChecked);
  ModelDownloader d(model(), staging(), c.summarizersPath());
  // As in main().
  connect(&d, &ModelDownloader::installed, &helpers, [&]() {
    if (c.activeBackendIsLocal())
      c.selectDefaultModel();
    helpers.reloadLocalModels();
  });
  QCOMPARE(run(d), QString());
  QCOMPARE(helpers.localModelList(), QStringList{"Tiny"});
  QCOMPARE(c.activeModel(), "Tiny");
  QCOMPARE(checked.size(), 1);
  QCOMPARE(checked[0][1].toStringList(), QStringList{"Tiny"});
}

void TestModelDownloader::offeredOnlyWithoutLocalModel() {
  ConfigManager c;
  const QString dir = c.summarizersPath();
  QDir(dir).removeRecursively();
  c.setModelPromptDismissed(false);
  Helpers h(&c);
  QVERIFY(h.needsLocalModel());
  // Any other model, whatever its name, added behind the app's back.
  write(dir + "/Gemma/gemma-4.gguf", "x");
  QVERIFY(!h.needsLocalModel());
  QDir(dir).removeRecursively();
  QVERIFY(h.needsLocalModel());
  // Not usable models: an empty folder, an mmproj alone, an unfinished file.
  QVERIFY(QDir().mkpath(dir + "/empty"));
  write(dir + "/a/mmproj-F16.gguf", "x");
  write(dir + "/b/model.gguf.part", "x");
  QVERIFY(h.needsLocalModel());
  QDir(dir).removeRecursively();

  c.setModelPromptDismissed(true);
  QVERIFY(!h.needsLocalModel());
  c.setModelPromptDismissed(false);
  c.setBackend("Remote", "http://127.0.0.1:1/v1", "");
  c.setActiveBackend("Remote");
  QVERIFY(!h.needsLocalModel());
  c.setActiveBackend("Llama.cpp");
  c.removeBackend("Remote");
  QVERIFY(h.needsLocalModel());
}

QTEST_GUILESS_MAIN(TestModelDownloader)
#include "tst_modeldownloader.moc"
