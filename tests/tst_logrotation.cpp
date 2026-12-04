// LogRotation: the logs of the previous runs.

#include "logredact.h"
#include "logrotation.h"

#include <QTemporaryDir>
#include <QtTest>

class TestLogRotation : public QObject {
  Q_OBJECT

  static void write(const QString &path, const QByteArray &text) {
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(text);
  }

  static QByteArray read(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
  }

private slots:
  void noLog() {
    QTemporaryDir dir;
    LogRotation::rotate(dir.path(), "Hodeia");
    QVERIFY(QDir(dir.path()).isEmpty());
  }

  void emptyLog() {
    QTemporaryDir dir;
    write(dir.filePath("Hodeia.log"), "");
    write(dir.filePath("Hodeia.1.log"), "old");
    LogRotation::rotate(dir.path(), "Hodeia");
    QCOMPARE(read(dir.filePath("Hodeia.1.log")), QByteArray("old"));
    QVERIFY(!QFile::exists(dir.filePath("Hodeia.2.log")));
  }

  void keepsTheLastRuns() {
    QTemporaryDir dir;
    for (int run = 1; run <= LogRotation::kKept + 3; ++run) {
      LogRotation::rotate(dir.path(), "Hodeia");
      write(dir.filePath("Hodeia.log"), QByteArray::number(run));
    }
    const int last = LogRotation::kKept + 3;
    for (int n = 0; n <= LogRotation::kKept; ++n)
      QCOMPARE(read(LogRotation::pathOf(dir.path(), "Hodeia", n)),
               QByteArray::number(last - n));
    QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(),
             LogRotation::kKept + 1);
  }

  // S4: secrets out of the log lines.
  void redactsSecrets() {
    QCOMPARE(LogRedact::apply("URL: \"https://api.openalex.org/works?filter=x&api_key=abc123&page=2\""),
             QString("URL: \"https://api.openalex.org/works?filter=x&api_key=***&page=2\""));
    QCOMPARE(LogRedact::apply("https://h/v1?key=SECRET"), QString("https://h/v1?key=***"));
    QCOMPARE(LogRedact::apply("Authorization: Bearer sk-ant-xyz.123"),
             QString("Authorization: Bearer ***"));
    QCOMPARE(LogRedact::apply("x-api-key: sk-1"), QString("x-api-key: ***"));
    // Left alone: no secret.
    QCOMPARE(LogRedact::apply("cache_key=1 monkey=2 per-page=20"),
             QString("cache_key=1 monkey=2 per-page=20"));
  }

  // The logs written before are rewritten without the key, and private.
  void scrubsOldLogs() {
    QTemporaryDir dir;
    const QString path = dir.filePath("Hodeia.1.log");
    write(path, "a\nURL: x?api_key=abc&y=1\nb\n");
    LogRedact::scrubFile(path);
    QCOMPARE(read(path), QByteArray("a\nURL: x?api_key=***&y=1\nb\n"));
#ifndef Q_OS_WIN
    QCOMPARE(QFile::permissions(path) & (QFile::ReadOther | QFile::ReadGroup),
             QFileDevice::Permissions{});
#endif
  }

  void otherFilesUntouched() {
    QTemporaryDir dir;
    write(dir.filePath("Hodeia.log"), "app");
    write(dir.filePath("Hodeia-mcp.log"), "mcp");
    LogRotation::rotate(dir.path(), "Hodeia");
    QCOMPARE(read(dir.filePath("Hodeia.1.log")), QByteArray("app"));
    QCOMPARE(read(dir.filePath("Hodeia-mcp.log")), QByteArray("mcp"));
  }

#ifdef Q_OS_WIN
  // A second instance: the log of the first one, still open, is left alone.
  void logInUse() {
    QTemporaryDir dir;
    write(dir.filePath("Hodeia.1.log"), "old");
    FILE *f = fopen(dir.filePath("Hodeia.log").toUtf8().constData(), "ab");
    QVERIFY(f);
    fputs("first", f);
    fflush(f);
    LogRotation::rotate(dir.path(), "Hodeia");
    QCOMPARE(read(dir.filePath("Hodeia.1.log")), QByteArray("old"));
    QCOMPARE(read(dir.filePath("Hodeia.log")), QByteArray("first"));
    QVERIFY(!QFile::exists(dir.filePath("Hodeia.2.log")));
    fclose(f);
  }
#endif
};

QTEST_GUILESS_MAIN(TestLogRotation)
#include "tst_logrotation.moc"
