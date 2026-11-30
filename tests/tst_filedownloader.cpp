// Unit tests for FileDownloader: download, verification and resume, against
// a local HTTP server.

#include "filedownloader.h"

#include <QCryptographicHash>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

class TestFileDownloader : public QObject {
  Q_OBJECT

  QTcpServer m_server;
  std::unique_ptr<QTemporaryDir> m_dir;
  QByteArray m_body;
  QByteArray m_error;          // status line sent instead of the file
  QByteArray m_contentRange;   // sent instead of the right one
  bool m_ranges = true;        // the server knows Range
  bool m_redirect = false;     // /file redirects to /real (as GitHub does)
  qint64 m_truncateAt = -1;    // send only that much, then close
  bool m_hang = false;         // send the start of the body, keep it open
  QList<qint64> m_requests;    // offset of each request for the file

  QString path() const { return m_dir->path() + "/sub/model.gguf"; }
  QString part() const { return FileDownloader::partPath(path()); }

  FileDownloader::Item item() const {
    return {QUrl(QStringLiteral("http://127.0.0.1:%1/file")
                     .arg(m_server.serverPort())),
            path(), m_body.size(),
            QCryptographicHash::hash(m_body, QCryptographicHash::Sha256)
                .toHex()};
  }

  void answer(QTcpSocket *s, const QByteArray &head);

  void write(const QString &file, const QByteArray &data) {
    QVERIFY(QDir().mkpath(QFileInfo(file).path()));
    QFile f(file);
    QVERIFY(f.open(QIODevice::WriteOnly));
    QCOMPARE(f.write(data), data.size());
  }

  QByteArray read(const QString &file) const {
    QFile f(file);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray("<absent>");
  }

  // Run to the end: "" = finished, else the error.
  QString run(FileDownloader &d, const FileDownloader::Item &i) {
    QSignalSpy ok(&d, &FileDownloader::finished);
    QSignalSpy bad(&d, &FileDownloader::failed);
    d.start(i);
    if (!QTest::qWaitFor([&]() { return ok.size() + bad.size() > 0; }, 10000))
      return "timeout";
    QTest::qWait(20); // no second signal
    if (ok.size() + bad.size() != 1 || d.running())
      return "more than one end";
    return ok.isEmpty() ? bad[0][0].toString() : QString();
  }
  QString run(const FileDownloader::Item &i) {
    FileDownloader d;
    return run(d, i);
  }

  void checkDone() {
    QVERIFY(read(path()) == m_body);
    QVERIFY(!QFile::exists(part()));
  }

private slots:
  void initTestCase();
  void init();
  void downloads();
  void redirected();
  void resumes();
  void resumesAfterRedirect();
  void serverWithoutRange();
  void wrongHash();
  void corruptedPart();
  void corruptedCompletePart();
  void corruptedPartAndWrongHash();
  void completePart();
  void tooLongPart();
  void tooLong();
  void badContentRange();
  void rangeNotSatisfiable();
  void httpError();
  void cutThenResumed();
  void shortBodyWithoutError();
  void unreachable();
  void paused();
  void pausedWhileHashing();
  void pausedFromSlot();
  void destroyed();
  void canceled();
  void replacesExisting();
  void keepsExistingOnFailure();
  void cannotReplace();
  void diskFull();
  void cannotCreateFolder();
  void invalidItem();
  void ignoredWhileRunning();
  void progress();
};

void TestFileDownloader::answer(QTcpSocket *s, const QByteArray &head) {
  if (m_redirect && head.startsWith("GET /file ")) {
    s->write("HTTP/1.1 302 Found\r\nLocation: /real\r\n"
             "Content-Length: 5\r\nConnection: close\r\n\r\nmoved");
    s->disconnectFromHost();
    return;
  }
  static const QRegularExpression re(
      "\r\nrange: bytes=(\\d+)-\r\n",
      QRegularExpression::CaseInsensitiveOption);
  const auto m = re.match(QString::fromLatin1(head));
  const qint64 asked = m.hasMatch() ? m.captured(1).toLongLong() : 0;
  m_requests << asked;
  if (!m_error.isEmpty()) {
    s->write("HTTP/1.1 " + m_error +
             "\r\nContent-Length: 5\r\nConnection: close\r\n\r\noops!");
    s->disconnectFromHost();
    return;
  }
  const qint64 from = m_ranges ? asked : 0;
  const QByteArray body = m_body.mid(from);
  QByteArray h = from > 0 ? "HTTP/1.1 206 Partial Content\r\n"
                          : "HTTP/1.1 200 OK\r\n";
  if (from > 0)
    h += "Content-Range: " +
         (m_contentRange.isEmpty()
              ? "bytes " + QByteArray::number(from) + "-" +
                    QByteArray::number(m_body.size() - 1) + "/" +
                    QByteArray::number(m_body.size())
              : m_contentRange) +
         "\r\n";
  s->write(h + "Content-Length: " + QByteArray::number(body.size()) +
           "\r\nConnection: close\r\n\r\n");
  if (m_hang) {
    s->write(body.left(1000));
    return;
  }
  s->write(m_truncateAt < 0 ? body : body.left(m_truncateAt));
  s->disconnectFromHost();
}

void TestFileDownloader::initTestCase() {
  QVERIFY(m_server.listen(QHostAddress::LocalHost));
  connect(&m_server, &QTcpServer::newConnection, this, [this]() {
    QTcpSocket *s = m_server.nextPendingConnection();
    connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
    connect(s, &QTcpSocket::readyRead, s, [this, s]() {
      const QByteArray head = s->readAll();
      if (head.contains("\r\n\r\n"))
        answer(s, head);
    });
  });
}

void TestFileDownloader::init() {
  m_dir = std::make_unique<QTemporaryDir>();
  // Not a constant: a wrong offset must change the hash.
  static const QByteArray body = [] {
    QByteArray b;
    for (int i = 0; b.size() < 6000000; ++i)
      b += QByteArray::number(i);
    return b;
  }();
  m_body = body;
  m_error.clear();
  m_contentRange.clear();
  m_ranges = true;
  m_redirect = false;
  m_truncateAt = -1;
  m_hang = false;
  m_requests.clear();
}

void TestFileDownloader::downloads() {
  FileDownloader d;
  auto i = item();
  i.sha256 = i.sha256.toUpper();
  QCOMPARE(run(d, i), QString());
  checkDone();
  QCOMPARE(d.filePath(), path());
  QCOMPARE(d.progress(), 1.0);
  QCOMPARE(m_requests, QList<qint64>{0});
}

void TestFileDownloader::redirected() {
  m_redirect = true;
  QCOMPARE(run(item()), QString());
  checkDone();
}

void TestFileDownloader::resumes() {
  write(part(), m_body.left(5000000)); // several hash slices
  QCOMPARE(FileDownloader::partialSize(path()), 5000000);
  QCOMPARE(run(item()), QString());
  checkDone();
  QCOMPARE(m_requests, QList<qint64>{5000000});
}

void TestFileDownloader::resumesAfterRedirect() {
  m_redirect = true;
  write(part(), m_body.left(1000));
  QCOMPARE(run(item()), QString());
  checkDone();
  QCOMPARE(m_requests, QList<qint64>{1000});
}

void TestFileDownloader::serverWithoutRange() {
  m_ranges = false;
  write(part(), m_body.left(1000));
  QCOMPARE(run(item()), QString());
  checkDone();
  QCOMPARE(m_requests, QList<qint64>{1000});
}

void TestFileDownloader::wrongHash() {
  auto i = item();
  i.sha256 = QByteArray(64, '0');
  QVERIFY(run(i).contains("not the expected"));
  QVERIFY(!QFile::exists(path()) && !QFile::exists(part()));
  QCOMPARE(m_requests.size(), 1);
}

void TestFileDownloader::corruptedPart() {
  write(part(), QByteArray(1000, '?'));
  QCOMPARE(run(item()), QString());
  checkDone();
  QCOMPARE(m_requests, (QList<qint64>{1000, 0}));
}

void TestFileDownloader::corruptedCompletePart() {
  write(part(), QByteArray(m_body.size(), '?'));
  QCOMPARE(run(item()), QString());
  checkDone();
  QCOMPARE(m_requests, QList<qint64>{0});
}

void TestFileDownloader::corruptedPartAndWrongHash() {
  // Downloaded again once, not for ever.
  write(part(), m_body.left(1000));
  auto i = item();
  i.sha256 = QByteArray(64, '0');
  QVERIFY(run(i).contains("not the expected"));
  QCOMPARE(m_requests, (QList<qint64>{1000, 0}));
  QVERIFY(!QFile::exists(path()) && !QFile::exists(part()));
}

void TestFileDownloader::completePart() {
  write(part(), m_body);
  QCOMPARE(run(item()), QString());
  checkDone();
  QVERIFY(m_requests.isEmpty());
}

void TestFileDownloader::tooLongPart() {
  write(part(), m_body + "more");
  QCOMPARE(run(item()), QString());
  checkDone();
  QCOMPARE(m_requests, QList<qint64>{0});
}

void TestFileDownloader::tooLong() {
  auto i = item();
  i.size = 1000;
  FileDownloader d;
  QVERIFY(run(d, i).contains("not the expected"));
  QVERIFY(d.received() <= i.size); // stopped, not downloaded to the end
  QVERIFY(!QFile::exists(path()) && !QFile::exists(part()));
}

void TestFileDownloader::badContentRange() {
  for (const QByteArray &range :
       {QByteArray("bytes 0-5/6"), QByteArray("bytes 1000-1999/2000"),
        // The right total, another offset.
        "bytes 500-" + QByteArray::number(m_body.size() - 1) + "/" +
            QByteArray::number(m_body.size()),
        QByteArray("nonsense")}) {
    m_contentRange = range;
    write(part(), m_body.left(1000));
    QVERIFY(run(item()).contains("not the expected"));
    QVERIFY(!QFile::exists(path()) && !QFile::exists(part()));
  }
}

void TestFileDownloader::rangeNotSatisfiable() {
  m_error = "416 Range Not Satisfiable";
  write(part(), m_body.left(1000));
  QVERIFY(run(item()).contains("not the expected"));
  QVERIFY(!QFile::exists(part()));
}

void TestFileDownloader::httpError() {
  for (const char *status : {"404 Not Found", "503 Service Unavailable"}) {
    m_error = status;
    write(part(), m_body.left(1000));
    QVERIFY(run(item()).contains("failed"));
    // The error page must not end up in the .part.
    QVERIFY(read(part()) == m_body.left(1000));
    QVERIFY(!QFile::exists(path()));
  }
}

void TestFileDownloader::cutThenResumed() {
  m_truncateAt = 2000000;
  QVERIFY(run(item()).contains("failed"));
  QVERIFY(!QFile::exists(path()));
  const QByteArray kept = read(part());
  QVERIFY(!kept.isEmpty() && kept.size() <= 2000000);
  QVERIFY(m_body.startsWith(kept));
  m_truncateAt = -1;
  QCOMPARE(run(item()), QString());
  checkDone();
  QCOMPARE(m_requests, (QList<qint64>{0, kept.size()}));
}

void TestFileDownloader::shortBodyWithoutError() {
  // The server's whole file is shorter than expected.
  auto i = item();
  i.size += 10;
  QVERIFY(run(i).contains("not the expected"));
  QVERIFY(!QFile::exists(path()) && !QFile::exists(part()));
}

void TestFileDownloader::unreachable() {
  QTcpServer closed;
  QVERIFY(closed.listen(QHostAddress::LocalHost));
  auto i = item();
  i.url.setPort(closed.serverPort());
  closed.close();
  write(part(), m_body.left(1000));
  QVERIFY(run(i).contains("failed"));
  QVERIFY(read(part()) == m_body.left(1000));
}

void TestFileDownloader::paused() {
  m_hang = true;
  FileDownloader d;
  QSignalSpy bad(&d, &FileDownloader::failed);
  d.start(item());
  QTRY_COMPARE(d.received(), 1000);
  d.pause();
  QVERIFY(!d.running());
  QCOMPARE(FileDownloader::partialSize(path()), 1000);
  QCOMPARE(bad.size(), 0);
  m_hang = false;
  QCOMPARE(run(d, item()), QString());
  checkDone();
  QCOMPARE(m_requests, (QList<qint64>{0, 1000}));
}

void TestFileDownloader::pausedWhileHashing() {
  write(part(), m_body.left(5000000));
  FileDownloader d;
  d.start(item());
  QVERIFY(d.running());
  d.pause();
  QTest::qWait(50);
  QVERIFY(!d.running() && m_requests.isEmpty());
  QVERIFY(read(part()) == m_body.left(5000000));
  QCOMPARE(run(d, item()), QString());
  checkDone();
}

void TestFileDownloader::pausedFromSlot() {
  FileDownloader d;
  QSignalSpy ok(&d, &FileDownloader::finished);
  QSignalSpy bad(&d, &FileDownloader::failed);
  // At every stage: mid-download, then on the last byte.
  for (const double at : {0.1, 1.0}) {
    const auto c = connect(&d, &FileDownloader::progressChanged, &d, [&]() {
      if (d.progress() >= at)
        d.pause();
    });
    d.start(item());
    QTRY_VERIFY(!d.running());
    QTest::qWait(50);
    disconnect(c);
    QCOMPARE(ok.size() + bad.size(), 0);
    QVERIFY(!QFile::exists(path()));
    QVERIFY(m_body.startsWith(read(part())));
  }
  QCOMPARE(run(d, item()), QString());
  checkDone();
}

void TestFileDownloader::destroyed() {
  m_hang = true;
  {
    FileDownloader d;
    d.start(item());
    QTRY_COMPARE(d.received(), 1000);
  }
  QVERIFY(read(part()) == m_body.left(1000));
}

void TestFileDownloader::canceled() {
  m_hang = true;
  FileDownloader d;
  QSignalSpy bad(&d, &FileDownloader::failed);
  d.start(item());
  QTRY_COMPARE(d.received(), 1000);
  d.cancel();
  QVERIFY(!d.running() && !QFile::exists(part()));
  QCOMPARE(bad.size(), 0);
  m_hang = false;
  QCOMPARE(run(d, item()), QString());
  checkDone();
  QCOMPARE(m_requests, (QList<qint64>{0, 0}));
  // Once finished, nothing to cancel: the file stays.
  d.cancel();
  checkDone();
}

void TestFileDownloader::replacesExisting() {
  write(path(), "old");
  QCOMPARE(run(item()), QString());
  checkDone();
}

void TestFileDownloader::keepsExistingOnFailure() {
  write(path(), "old");
  auto i = item();
  i.sha256 = QByteArray(64, '0');
  QVERIFY(!run(i).isEmpty());
  QCOMPARE(read(path()), QByteArray("old"));
}

void TestFileDownloader::cannotReplace() {
  // A folder at the destination; the verified .part stays.
  QVERIFY(QDir().mkpath(path()));
  QVERIFY(run(item()).contains("replace"));
  QVERIFY(read(part()) == m_body);
  QVERIFY(QDir().rmdir(path()));
  QCOMPARE(run(item()), QString());
  checkDone();
  QCOMPARE(m_requests.size(), 1);
}

void TestFileDownloader::diskFull() {
  auto i = item();
  i.size = qint64(1) << 60;
  QVERIFY(run(i).contains("disk space"));
  QVERIFY(m_requests.isEmpty() && !QFile::exists(part()));
}

void TestFileDownloader::cannotCreateFolder() {
  write(m_dir->path() + "/sub", "a file");
  QVERIFY(run(item()).contains("folder"));
  QVERIFY(m_requests.isEmpty());
}

void TestFileDownloader::invalidItem() {
  for (int field = 0; field < 4; ++field) {
    auto i = item();
    if (field == 0)
      i.url = QUrl();
    else if (field == 1)
      i.path.clear();
    else if (field == 2)
      i.size = 0;
    else
      i.sha256.clear();
    QVERIFY(run(i).contains("not valid"));
  }
  QVERIFY(m_requests.isEmpty());
}

void TestFileDownloader::ignoredWhileRunning() {
  FileDownloader d;
  QSignalSpy ok(&d, &FileDownloader::finished);
  d.start(item());
  auto other = item();
  other.path += "2";
  d.start(other);
  QCOMPARE(d.filePath(), path());
  QVERIFY(ok.wait(10000));
  checkDone();
  QCOMPARE(m_requests.size(), 1);
}

void TestFileDownloader::progress() {
  write(part(), m_body.left(3000000));
  FileDownloader d;
  double last = -1;
  bool increasing = true;
  int count = 0;
  connect(&d, &FileDownloader::progressChanged, &d, [&]() {
    increasing = increasing && d.progress() >= last;
    last = d.progress();
    ++count;
  });
  QCOMPARE(run(d, item()), QString());
  QVERIFY(increasing);
  QCOMPARE(last, 1.0);
  QVERIFY(count <= 1002);
}

QTEST_GUILESS_MAIN(TestFileDownloader)
#include "tst_filedownloader.moc"
