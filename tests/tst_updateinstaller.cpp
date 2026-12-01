// Unit tests for UpdateInstaller: the download and its verification, against
// a local HTTP server.

#include "updateinstaller.h"

#include <QCryptographicHash>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

class TestUpdateInstaller : public QObject {
  Q_OBJECT

  QTcpServer m_server;
  QByteArray m_body;
  QByteArray m_status = "200 OK";
  qint64 m_truncateAt = -1; // send only that much, then close
  bool m_hang = false;      // send the start of the body, keep it open
  QList<qint64> m_offsets;  // first byte asked, per request

  UpdateChecker::Release release() const {
    UpdateChecker::Release r;
    r.version = "2.0";
    r.installerUrl =
        QStringLiteral("http://127.0.0.1:%1/setup").arg(m_server.serverPort());
    r.installerSize = m_body.size();
    r.installerSha256 =
        QCryptographicHash::hash(m_body, QCryptographicHash::Sha256).toHex();
    return r;
  }

private slots:
  void initTestCase();
  void init();
  void verified();
  void wrongHash();
  void tooLong();
  void truncated();
  void httpError();
  void cancelled();
  void notOffered();
  void cleansLeftovers();
  void resumesAfterCut();
  void resumesAfterRestart();
  void cancelDropsPart();
  void dropsOtherVersions();
  void keepsVerified();
  void verifiesKept();
};

void TestUpdateInstaller::initTestCase() {
  QCoreApplication::setApplicationVersion("1.5");
  QVERIFY(m_server.listen(QHostAddress::LocalHost));
  connect(&m_server, &QTcpServer::newConnection, this, [this]() {
    QTcpSocket *s = m_server.nextPendingConnection();
    connect(s, &QTcpSocket::readyRead, s, [this, s]() {
      const QByteArray request = s->readAll();
      if (!request.contains("\r\n\r\n"))
        return;
      static const QRegularExpression range(
          QStringLiteral("\r\nrange: bytes=(\\d+)-"),
          QRegularExpression::CaseInsensitiveOption);
      const auto m = range.match(QString::fromLatin1(request));
      const qint64 from = m.hasMatch() ? m.captured(1).toLongLong() : 0;
      m_offsets.append(from);
      const QByteArray body = m_body.mid(from);
      QByteArray head = "HTTP/1.1 " + m_status + "\r\n";
      if (from > 0)
        head = "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " +
               QByteArray::number(from) + "-" +
               QByteArray::number(m_body.size() - 1) + "/" +
               QByteArray::number(m_body.size()) + "\r\n";
      s->write(head + "Content-Length: " + QByteArray::number(body.size()) +
               "\r\n\r\n");
      if (m_hang) {
        s->write(body.left(1000));
        return;
      }
      s->write(m_truncateAt < 0 ? body : body.left(m_truncateAt));
      s->disconnectFromHost();
    });
  });
}

void TestUpdateInstaller::init() {
  m_body = QByteArray(3000000, 'x') + "end";
  m_status = "200 OK";
  m_truncateAt = -1;
  m_hang = false;
  m_offsets.clear();
}

void TestUpdateInstaller::verified() {
  QTemporaryDir dir;
  UpdateInstaller u(dir.path() + "/updates", true);
  QSignalSpy ok(&u, &UpdateInstaller::downloaded);
  u.setRelease(release());
  QVERIFY(u.canInstall());
  u.download();
  QVERIFY(u.downloading());
  QVERIFY(ok.wait(5000));
  QVERIFY(u.ready() && !u.downloading());
  QCOMPARE(u.progress(), 1.0);
  QFile f(u.filePath());
  QVERIFY(f.open(QIODevice::ReadOnly));
  QCOMPARE(f.readAll(), m_body);
  f.close(); // Windows does not remove an open file
  // The same release again keeps the file, another one drops it.
  u.setRelease(release());
  QVERIFY(u.ready());
  m_body += "other";
  u.setRelease(release());
  QVERIFY(!u.ready() && !QFile::exists(u.filePath()));
}

#define EXPECT_FAILURE(r)                                                      \
  QTemporaryDir dir;                                                           \
  UpdateInstaller u(dir.path(), true);                                         \
  QSignalSpy bad(&u, &UpdateInstaller::failed);                                \
  u.setRelease(r);                                                             \
  u.download();                                                                \
  QVERIFY(bad.wait(5000));                                                     \
  QCOMPARE(bad.size(), 1);                                                     \
  QVERIFY(!u.ready() && !u.downloading() && !u.launch());                      \
  QVERIFY(!QFile::exists(u.filePath()))

void TestUpdateInstaller::wrongHash() {
  auto r = release();
  r.installerSha256 = QByteArray(64, '0');
  EXPECT_FAILURE(r);
}

void TestUpdateInstaller::tooLong() {
  auto r = release();
  r.installerSize = 1000;
  EXPECT_FAILURE(r);
}

void TestUpdateInstaller::truncated() {
  m_truncateAt = 1000;
  EXPECT_FAILURE(release());
}

void TestUpdateInstaller::httpError() {
  m_status = "404 Not Found";
  EXPECT_FAILURE(release());
}

void TestUpdateInstaller::cancelled() {
  m_hang = true;
  QTemporaryDir dir;
  UpdateInstaller u(dir.path(), true);
  QSignalSpy bad(&u, &UpdateInstaller::failed);
  u.setRelease(release());
  u.download();
  QTest::qWait(100);
  QVERIFY(u.downloading());
  u.cancel();
  QVERIFY(!u.downloading() && !u.ready());
  QVERIFY(!QFile::exists(u.filePath()));
  QCOMPARE(bad.size(), 0);
  // And it can be started again.
  m_hang = false;
  QSignalSpy ok(&u, &UpdateInstaller::downloaded);
  u.download();
  QVERIFY(ok.wait(5000));
}

void TestUpdateInstaller::notOffered() {
  QTemporaryDir dir;
  UpdateInstaller unsupported(dir.path(), false);
  unsupported.setRelease(release());
  QVERIFY(!unsupported.canInstall());
  UpdateInstaller u(dir.path(), true);
  auto r = release();
  r.installerUrl.clear();
  u.setRelease(r);
  QVERIFY(!u.canInstall());
  u.download();
  QVERIFY(!u.downloading());
}

void TestUpdateInstaller::cleansLeftovers() {
  QTemporaryDir dir;
  for (const char *name : {"/Hodeia-1.0-x64.exe", "/other.txt"}) {
    QFile f(dir.path() + name);
    QVERIFY(f.open(QIODevice::WriteOnly));
  }
  UpdateInstaller u(dir.path(), true);
  QVERIFY(!QFile::exists(dir.path() + "/Hodeia-1.0-x64.exe"));
  QVERIFY(QFile::exists(dir.path() + "/other.txt"));
}

void TestUpdateInstaller::resumesAfterCut() {
  QTemporaryDir dir;
  UpdateInstaller u(dir.path(), true);
  QSignalSpy bad(&u, &UpdateInstaller::failed);
  u.setRelease(release());
  m_truncateAt = 1000;
  u.download();
  QVERIFY(bad.wait(5000));
  m_truncateAt = -1;
  QSignalSpy ok(&u, &UpdateInstaller::downloaded);
  u.download();
  QVERIFY(ok.wait(5000));
  QCOMPARE(m_offsets, (QList<qint64>{0, 1000}));
  QFile f(u.filePath());
  QVERIFY(f.open(QIODevice::ReadOnly));
  QCOMPARE(f.readAll(), m_body);
}

void TestUpdateInstaller::resumesAfterRestart() {
  QTemporaryDir dir;
  m_hang = true;
  {
    UpdateInstaller u(dir.path(), true);
    u.setRelease(release());
    u.download();
    const QString part = FileDownloader::partPath(u.filePath());
    QTRY_VERIFY(u.progress() > 0 || FileDownloader::partialSize(u.filePath()) > 0);
    QVERIFY(QFile::exists(part));
  } // the app is closed
  m_hang = false;
  UpdateInstaller u(dir.path(), true);
  QSignalSpy ok(&u, &UpdateInstaller::downloaded);
  u.setRelease(release());
  QVERIFY(!u.ready());
  u.download();
  QVERIFY(ok.wait(5000));
  QCOMPARE(m_offsets, (QList<qint64>{0, 1000}));
}

void TestUpdateInstaller::cancelDropsPart() {
  QTemporaryDir dir;
  m_hang = true;
  UpdateInstaller u(dir.path(), true);
  u.setRelease(release());
  u.download();
  QTest::qWait(100);
  QVERIFY(QFile::exists(FileDownloader::partPath(u.filePath())));
  u.cancel();
  QVERIFY(!QFile::exists(FileDownloader::partPath(u.filePath())));
}

void TestUpdateInstaller::dropsOtherVersions() {
  QTemporaryDir dir;
  for (const char *name :
       {"/Hodeia-1.0-x64.exe.part", "/Hodeia-1.9-x64.exe",
        "/Hodeia-1.9-x64.exe.part", "/Hodeia-2.0-x64.exe.part",
        "/other.part"}) {
    QFile f(dir.path() + name);
    QVERIFY(f.open(QIODevice::WriteOnly));
  }
  UpdateInstaller u(dir.path(), true);
  // Older than this version (1.5).
  QVERIFY(!QFile::exists(dir.path() + "/Hodeia-1.0-x64.exe.part"));
  QVERIFY(QFile::exists(dir.path() + "/Hodeia-1.9-x64.exe"));
  QVERIFY(QFile::exists(dir.path() + "/Hodeia-1.9-x64.exe.part"));
  u.setRelease(release()); // 2.0
  QVERIFY(!QFile::exists(dir.path() + "/Hodeia-1.9-x64.exe"));
  QVERIFY(!QFile::exists(dir.path() + "/Hodeia-1.9-x64.exe.part"));
  QVERIFY(QFile::exists(dir.path() + "/Hodeia-2.0-x64.exe.part"));
  QVERIFY(QFile::exists(dir.path() + "/other.part"));
}

void TestUpdateInstaller::keepsVerified() {
  QTemporaryDir dir;
  {
    UpdateInstaller u(dir.path(), true);
    QSignalSpy ok(&u, &UpdateInstaller::downloaded);
    u.setRelease(release());
    u.download();
    QVERIFY(ok.wait(5000));
  } // the app is closed, the update not installed
  m_offsets.clear();
  UpdateInstaller u(dir.path(), true);
  QSignalSpy ok(&u, &UpdateInstaller::downloaded);
  u.setRelease(release());
  QVERIFY(!u.ready()); // not before it is verified again
  u.download();
  QVERIFY(ok.wait(5000));
  QVERIFY(u.ready() && QFile::exists(u.filePath()));
  QVERIFY(m_offsets.isEmpty()); // nothing downloaded
}

void TestUpdateInstaller::verifiesKept() {
  QTemporaryDir dir;
  QFile f(dir.path() + "/Hodeia-2.0-x64.exe");
  QVERIFY(f.open(QIODevice::WriteOnly));
  f.write(QByteArray(m_body.size(), 'z'));
  f.close();
  UpdateInstaller u(dir.path(), true);
  QSignalSpy ok(&u, &UpdateInstaller::downloaded);
  u.setRelease(release());
  u.download();
  QVERIFY(ok.wait(5000));
  QCOMPARE(m_offsets, (QList<qint64>{0})); // downloaded again
  QVERIFY(f.open(QIODevice::ReadOnly));
  QCOMPARE(f.readAll(), m_body);
}

QTEST_GUILESS_MAIN(TestUpdateInstaller)
#include "tst_updateinstaller.moc"
