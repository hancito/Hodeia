// LogRotation: the logs of the previous runs.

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
