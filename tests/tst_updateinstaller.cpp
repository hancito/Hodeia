// Unit tests for UpdateInstaller: the download and its verification, against
// a local HTTP server.

#include "updateinstaller.h"

#include <QCryptographicHash>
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
};

void TestUpdateInstaller::initTestCase() {
  QVERIFY(m_server.listen(QHostAddress::LocalHost));
  connect(&m_server, &QTcpServer::newConnection, this, [this]() {
    QTcpSocket *s = m_server.nextPendingConnection();
    connect(s, &QTcpSocket::readyRead, s, [this, s]() {
      if (!s->readAll().contains("\r\n\r\n"))
        return;
      s->write("HTTP/1.1 " + m_status + "\r\nContent-Length: " +
               QByteArray::number(m_body.size()) + "\r\n\r\n");
      if (m_hang) {
        s->write(m_body.left(1000));
        return;
      }
      s->write(m_truncateAt < 0 ? m_body : m_body.left(m_truncateAt));
      s->disconnectFromHost();
    });
  });
}

void TestUpdateInstaller::init() {
  m_body = QByteArray(3000000, 'x') + "end";
  m_status = "200 OK";
  m_truncateAt = -1;
  m_hang = false;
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

QTEST_GUILESS_MAIN(TestUpdateInstaller)
#include "tst_updateinstaller.moc"
