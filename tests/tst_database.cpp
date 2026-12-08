// DatabaseManager: the shared connection is never closed under a worker
// operation, nor a project deleted or cleared under an import.

#include "apppaths.h"
#include "configmanager.h"
#include "database.h"
#include "libraryrepository.h"
#include "projectmemory.h"
#include "sqlitedb.h"
#include "summaryproxymodel.h"
#include "summaryformat.h"
#include "sqlitevec.h"

#include <QDir>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTest>
#include <QThread>

class TestDatabase : public QObject {
  Q_OBJECT

private slots:
  void initTestCase();
  void init();
  void cleanup();

  void clearReleasesBackgroundConnections();
  void clearKeepsMemory();
  void operationBlocksProjectChanges();
  void operationWaitsForSwitch();
  void importBlocksDeleteAndClear();
  void unsafeProjectNamesRefused();
  void ownSummariesNotSeenAsExternal();
  void summarySearch();

private:
  ConfigManager *m_config = nullptr;
  SqliteVecManager *m_embeddings = nullptr;
  DatabaseManager *m_database = nullptr;
};

void TestDatabase::initTestCase() {
  QStandardPaths::setTestModeEnabled(true);
  QCoreApplication::setApplicationName("HodeiaTestDatabase");
}

void TestDatabase::init() {
  QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
      .removeRecursively();
  m_config = new ConfigManager;
  m_embeddings = new SqliteVecManager(m_config);
  m_database = new DatabaseManager(m_config, *m_embeddings);
  QVERIFY(m_database->isOpen());
}

void TestDatabase::cleanup() {
  delete m_database;
  delete m_embeddings;
  delete m_config;
  QDir(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation))
      .removeRecursively();
}

void TestDatabase::clearReleasesBackgroundConnections() {
  // The reindexer listens to databaseClosing to close its own connection
  // before the project's files are deleted.
  QSignalSpy closing(m_database, &DatabaseManager::databaseClosing);
  QCOMPARE(m_database->clearActiveProject(), QString());
  QCOMPARE(closing.count(), 1);
  QVERIFY(m_database->isOpen());
}

// Clearing a project removes its papers, not what the project is about.
void TestDatabase::clearKeepsMemory() {
  const QString project = m_config->lastProject();
  ProjectMemory memory(AppPaths::projectMemoryPath(project), project);
  QVERIFY(memory.setMemory("- The course is for L2."));
  QVERIFY(memory.propose("Cite in APA style.", "Opus"));
  QCOMPARE(m_database->clearActiveProject(), QString());
  QCOMPARE(memory.memory(), QString("- The course is for L2."));
  QCOMPARE(memory.proposals().size(), 1);
  QVERIFY(m_database->isOpen());
}

void TestDatabase::operationBlocksProjectChanges() {
  const QString first = m_config->lastProject();
  m_database->beginDbOperation();
  QVERIFY(!m_database->createProject("Second").isEmpty());
  QCOMPARE(m_config->lastProject(), first);
  QVERIFY(!m_database->clearActiveProject().isEmpty());
  QVERIFY(!m_database->deleteProjects({first}).isEmpty());
  QVERIFY(m_database->isOpen());
  m_database->endDbOperation();

  QCOMPARE(m_database->createProject("Second"), QString());
  QCOMPARE(m_config->lastProject(), QString("Second"));
}

void TestDatabase::operationWaitsForSwitch() {
  // An operation that begins while the GUI thread holds the connection
  // (closing/reopening it) waits, then finds it open.
  const QString first = m_config->lastProject();
  QCOMPARE(m_database->createProject("Second"), QString());
  bool openWhenStarted = false;
  QThread *worker = QThread::create([this, &openWhenStarted] {
    m_database->beginDbOperation();
    openWhenStarted = m_database->isOpen();
    m_database->endDbOperation();
  });
  QSignalSpy switched(m_database, &DatabaseManager::databaseSwitched);
  connect(m_database, &DatabaseManager::databaseSwitched, worker,
          [worker] { worker->start(); }, Qt::DirectConnection);
  QCOMPARE(m_database->switchProject(first), QString());
  QVERIFY(worker->wait(5000));
  QCOMPARE(switched.count(), 1);
  QVERIFY(openWhenStarted);
  delete worker;
}

void TestDatabase::importBlocksDeleteAndClear() {
  const QString first = m_config->lastProject();
  QCOMPARE(m_database->createProject("Second"), QString());
  // An import still writing to the first project after a switch.
  m_database->setIngestionTarget(m_config->projectDbPath(first));
  QVERIFY(!m_database->deleteProjects({first}).isEmpty());
  QVERIFY(m_config->projectList().contains(first));
  QCOMPARE(m_database->switchProject(first), QString()); // switching is safe
  QVERIFY(!m_database->clearActiveProject().isEmpty());

  m_database->setIngestionTarget(QString());
  QCOMPARE(m_database->clearActiveProject(), QString());
  QCOMPARE(m_database->deleteProjects({"Second"}), QString());
  QVERIFY(!m_config->projectList().contains("Second"));
}

// S1: a name is one folder under the projects root, never a path out of it
// ("..", "../..", a separator or a drive would reach the whole data folder).
void TestDatabase::unsafeProjectNamesRefused() {
  for (const QString &bad : {QStringLiteral(".."), QStringLiteral("."),
                             QStringLiteral("../.."), QStringLiteral(".hidden"),
                             QStringLiteral("a/b"), QStringLiteral("a\\b"),
                             QStringLiteral("C:"), QStringLiteral("a\nb")})
    QVERIFY2(!AppPaths::isSafeName(bad), qPrintable(bad));
  for (const QString &good : {QStringLiteral("Default"), QStringLiteral("Thèse 2026"),
                              QStringLiteral("v1.2")})
    QVERIFY2(AppPaths::isSafeName(good), qPrintable(good));

  const QString data = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
  QVERIFY(!m_config->deleteProjects({".."}).has_value());
  QVERIFY(!m_config->deleteProjects({"../.."}).has_value());
  QVERIFY(QFileInfo::exists(AppPaths::projectsRoot()));
  QVERIFY(QFileInfo::exists(data + "/config.json"));
  QVERIFY(!m_config->createProject("../Escaped").has_value());
  QVERIFY(!QFileInfo::exists(data + "/Escaped"));
  QVERIFY(!m_config->switchToProject("..").has_value());
}

// Lot 3: a summary HodeIA saved itself, then an import committing through
// its own connection, is not "written by another process"; a summary another
// connection saves still is.
void TestDatabase::ownSummariesNotSeenAsExternal() {
  QSignalSpy elsewhere(m_database, &DatabaseManager::summariesChangedElsewhere);
  PaperSummary summary;
  summary.title = QStringLiteral("Own");
  QVERIFY(LibraryRepository(m_database->db())
              .saveSummary("aaaa", summary, "{\"title\":\"Own\"}", "m"));
  QTest::qWait(2600); // one check sees the own write alone

  SqliteDb other; // an import's connection
  QVERIFY(other.open(m_config->projectDbPath(m_config->lastProject())));
  QVERIFY(other.exec("CREATE TABLE IF NOT EXISTS ImportProbe(x)"));
  QTest::qWait(2600);
  QCOMPARE(elsewhere.count(), 0);

  summary.title = QStringLiteral("Agent");
  QVERIFY(LibraryRepository(other).saveSummary("bbbb", summary,
                                               "{\"title\":\"Agent\"}", "m"));
  QVERIFY(elsewhere.wait(5000));
}

// The search of the summary list: every word, any order, no case or accent.
void TestDatabase::summarySearch() {
  const QString paper = QStringLiteral(
      "Cooperation in the Infinitely Repeated Prisoner's Dilemma "
      "Dal Bó, Pedro; Fréchette, Guillaume R. 2018 Journal of Economic Literature");
  QVERIFY(SummaryProxyModel::matches(paper, "dal bo"));
  QVERIFY(SummaryProxyModel::matches(paper, "frechette dal"));
  QVERIFY(SummaryProxyModel::matches(paper, "Guillaume Fréchette 2018"));
  QVERIFY(SummaryProxyModel::matches(paper, "prisoner's dilemma"));
  QVERIFY(SummaryProxyModel::matches(paper, "  repeated  "));
  QVERIFY(SummaryProxyModel::matches(paper, ""));
  QVERIFY(!SummaryProxyModel::matches(paper, "fudenberg"));
  QVERIFY(!SummaryProxyModel::matches(paper, "dal 2012"));
}

QTEST_MAIN(TestDatabase)
#include "tst_database.moc"
