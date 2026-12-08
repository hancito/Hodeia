// Unit tests for McpLibrary, the MCP tools over the library: a temporary
// HodeIA data folder (config.json + Projects/<name>/<name>.db) with two
// papers, one summarized with OpenAlex data, one only ingested.

#include "libraryrepository.h"
#include "localprompt.h"
#include "mcplibrary.h"
#include "projectmemory.h"
#include "projectstore.h"
#include "sqlitevec.h"
#include "zoterorepository.h"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>

namespace {

const QString kSummarized = "aaaaaaaaaaaa1111111111111111111a";
const QString kIngested = "bbbbbbbbbbbb2222222222222222222b";

void writeConfig(const QString &dir, const QString &project) {
  QFile f(dir + "/config.json");
  QVERIFY(f.open(QIODevice::WriteOnly));
  f.write(QJsonDocument(QJsonObject{{"lastProject", project}}).toJson());
}

QString dbPath(const QString &dir, const QString &project) {
  return dir + "/Projects/" + project + "/" + project + ".db";
}

void addChunk(SqliteDb &db, const QString &hash, int page, int idx,
              const QString &text, const QString &title) {
  SqliteStatement stmt = db.prepare(
      "INSERT INTO chunks (embedding, paper_hash, page, chunk_idx, "
      "chunk_text, citation, clean_title, page_metadata) "
      "VALUES (vec_f32(?), ?, ?, ?, ?, ?, ?, '')");
  (void)stmt.bind(1, QByteArray(384 * int(sizeof(float)), '\0'));
  (void)stmt.bind(2, hash);
  (void)stmt.bind(3, page);
  (void)stmt.bind(4, idx);
  (void)stmt.bind(5, text);
  (void)stmt.bind(6, title);
  (void)stmt.bind(7, title);
  QVERIFY(stmt.exec().has_value());
}

/// A project "Lib" with the two papers.
void makeLibrary(const QString &dir) {
  QDir().mkpath(dir + "/Projects/Lib");
  writeConfig(dir, "Lib");
  SqliteDb db;
  QVERIFY(ProjectStore::open(db, dbPath(dir, "Lib")).has_value());
  addChunk(db, kSummarized, 0, 0, "Page one text.", "a.pdf");
  addChunk(db, kSummarized, 2, 1, "Page three text.", "a.pdf");
  addChunk(db, kIngested, 0, 0, "Other paper.",
           "Carlin - 1989 - Why shirking varies");
  PaperSummary s;
  s.title = "Hybrid Choice Models";
  s.authors = {"J. Walker", "M. Ben-Akiva"};
  s.year = 2002;
  s.journal = "Math. Soc. Sci.";
  s.researchObjective = "Objective.";
  s.coreFindingsAndSignificance = {"Finding one"};
  const QString json = R"({"title":"Hybrid Choice Models","authors":["J. )"
                       R"(Walker","M. Ben-Akiva"],"year":2002,"journal":)"
                       R"("Math. Soc. Sci.","researchObjective":"Objective.",)"
                       R"("coreFindingsAndSignificance":["Finding one"]})";
  QVERIFY(LibraryRepository(db).saveSummary(kSummarized, s, json, "model-x"));
  // OpenAlex data: one work citing the paper.
  const QJsonArray citing{QJsonObject{
      {"display_name", "A citing work"},
      {"authors", QString("Doe, Jane") + QChar(0x1F) + "Roe, Rick"},
      {"publication_year", 2010},
      {"journal", "J. Econ."},
      {"doi", "https://doi.org/10.1/x"}}};
  SqliteStatement up = db.prepare(
      "UPDATE Citations SET cites = ?, cites_count = 1, cited_by = '[]', "
      "cited_by_count = 0 WHERE paper_hash = ?");
  (void)up.bind(1, QString::fromUtf8(
                       QJsonDocument(citing).toJson(QJsonDocument::Compact)));
  (void)up.bind(2, kSummarized);
  QVERIFY(up.exec().has_value());
  // Ingestion also adds a Summaries row, title = file name, no JSON.
  QVERIFY(db.exec("INSERT INTO Summaries (paper_hash, title, pages_num) "
                  "VALUES ('" + kIngested + "', 'Carlin.pdf', 1)"));
}

/// A second project "Other" with one paper, its page 1 OCR'd with maths.
void makeOther(const QString &dir) {
  QDir().mkpath(dir + "/Projects/Other/IMG");
  SqliteDb db;
  QVERIFY(ProjectStore::open(db, dbPath(dir, "Other")).has_value());
  SqliteStatement stmt = db.prepare(
      "INSERT INTO chunks (embedding, paper_hash, page, chunk_idx, "
      "chunk_text, citation, clean_title, page_metadata) "
      "VALUES (vec_f32(?), ?, 0, 0, ?, 'Les sondages', 'Les sondages', ?)");
  (void)stmt.bind(1, QByteArray(384 * int(sizeof(float)), '\0'));
  (void)stmt.bind(2, QString("cccccccccccc3333333333333333333c"));
  (void)stmt.bind(3, QString("La variance s'ecrit : [formula]"));
  (void)stmt.bind(4, QString(R"({"page":1,"scanned":true,"has_math":true})"));
  QVERIFY(stmt.exec().has_value());
  QVERIFY(db.exec("INSERT INTO Summaries (paper_hash, title, pages_num) "
                  "VALUES ('cccccccccccc3333333333333333333c', 'les_sondages', "
                  "1)"));
  QImage page(1654, 2339, QImage::Format_RGB888); // A4 at 200 DPI
  page.fill(Qt::white);
  QVERIFY(page.save(dir + "/Projects/Other/IMG/"
                          "cccccccccccc3333333333333333333c_page_001.png"));
}

} // namespace

class TestMcpLibrary : public QObject {
  Q_OBJECT

private slots:
  void init();
  void cleanup();
  void listPapers();
  void listFilter();
  void getSummary();
  void citationPages();
  void listPages();
  void saveSummary();
  void saveSummaryIncomplete();
  void saveSummaryReplace();
  void getSummaryNotSummarized();
  void getPage();
  void getCitations();
  void paperIds();
  void followsProjectSwitch();
  void missingProject();
  void otherSchemaVersion();
  void search();
  void zoteroPriority();
  void listProjects();
  void otherProject();
  void getPageImage();
  void pageDoubts();
  void pageBounds();
  void memory();

private:
  QTemporaryDir *m_dir = nullptr;
  McpLibrary *m_lib = nullptr;
};

void TestMcpLibrary::init() {
  m_dir = new QTemporaryDir;
  makeLibrary(m_dir->path());
  m_lib = new McpLibrary({m_dir->filePath("config.json"),
                          m_dir->filePath("Projects"), QString()});
}

void TestMcpLibrary::cleanup() {
  delete m_lib;
  delete m_dir;
}

void TestMcpLibrary::listPapers() {
  const auto out = m_lib->listPapers({});
  QVERIFY(out.has_value());
  QVERIFY(out->contains("Project \"Lib\": 2 paper(s)"));
  QVERIFY2(out->contains("[@aaaaaaaaaaaa] J. Walker; M. Ben-Akiva (2002). "
                         "Hybrid Choice Models. Math. Soc. Sci. 3 pages. "
                         "Summary: yes."),
           qPrintable(*out));
  // Ingested only: labelled from its file name, not "summarized".
  QVERIFY(out->contains("[@bbbbbbbbbbbb] Carlin (1989) — Why shirking varies. "
                        "1 pages. Summary: no"));
}

// With zoteroPriority in config.json, papers known to Zotero are named with
// Zotero's metadata (field by field); without it, nothing changes.
void TestMcpLibrary::zoteroPriority() {
  {
    SqliteDb db;
    QVERIFY(db.open(dbPath(m_dir->path(), "Lib")).has_value());
    ZoteroItemRow row;
    row.libraryId = 1;
    row.itemKey = "ITEMCARL";
    row.attachmentKey = "ATTCARL1";
    row.paperHash = kIngested;
    row.meta.title = "Why the incidence of shirking varies across employers";
    row.meta.authors = {"Carlin, Paul S."};
    row.meta.year = "1989";
    QVERIFY(ZoteroRepository(db).upsertItem(row).has_value());
    row.attachmentKey = "ATTWALK1";
    row.paperHash = kSummarized;
    row.meta.title = "Generalized random utility model";
    row.meta.authors = {"Walker, Joan", "Ben-Akiva, Moshe"};
    row.meta.year = ""; // Zotero has none: the summary's stays
    QVERIFY(ZoteroRepository(db).upsertItem(row).has_value());
  }
  // Off: as before.
  QVERIFY(m_lib->listPapers({})->contains("Hybrid Choice Models"));

  QFile f(m_dir->filePath("config.json"));
  QVERIFY(f.open(QIODevice::WriteOnly));
  f.write(QJsonDocument(QJsonObject{{"lastProject", "Lib"}, {"zoteroPriority", true}})
              .toJson());
  f.close();

  const auto out = m_lib->listPapers({});
  QVERIFY2(out->contains("[@aaaaaaaaaaaa] Joan Walker; Moshe Ben-Akiva (2002). "
                         "Generalized random utility model."),
           qPrintable(*out));
  QVERIFY2(out->contains("[@bbbbbbbbbbbb] Carlin (1989) — Why the incidence of "
                         "shirking varies across employers."),
           qPrintable(*out));
  const auto summary = m_lib->getSummary({{"paper", "aaaaaaaaaaaa"}});
  QVERIFY(summary->startsWith("[@aaaaaaaaaaaa] Generalized random utility model\n"));
  QVERIFY(summary->contains("Authors: Joan Walker; Moshe Ben-Akiva"));
  QVERIFY(summary->contains("## Research objective\nObjective.")); // content kept
}

void TestMcpLibrary::listFilter() {
  const auto out = m_lib->listPapers({{"filter", "SHIRKING"}});
  QVERIFY(out->contains("1 paper(s) matching"));
  QVERIFY(!out->contains("Hybrid"));
  QVERIFY(m_lib->listPapers({{"filter", "nothing like it"}})
              ->contains("No paper matches"));
}

void TestMcpLibrary::getSummary() {
  const auto out = m_lib->getSummary({{"paper", "aaaaaaaaaaaa"}});
  QVERIFY(out.has_value());
  QVERIFY(out->startsWith("[@aaaaaaaaaaaa] Hybrid Choice Models\n"));
  QVERIFY(out->contains("Authors: J. Walker; M. Ben-Akiva"));
  QVERIFY(out->contains("## Research objective\nObjective."));
  QVERIFY(out->contains("- Finding one"));
  QVERIFY(out->contains("model-x"));
}

void TestMcpLibrary::getSummaryNotSummarized() {
  const auto out = m_lib->getSummary({{"paper", "bbbbbbbbbbbb"}});
  QVERIFY(!out.has_value());
  QVERIFY(out.error().contains("no summary yet"));
}

void TestMcpLibrary::getPage() {
  auto out = m_lib->getPage({{"paper", "[@aaaaaaaaaaaa:p3]"}, {"page", 3}});
  QVERIFY(out.has_value());
  QVERIFY(out->startsWith("[@aaaaaaaaaaaa:p3] Walker & Ben-Akiva (2002) — "
                          "Hybrid Choice Models, p. 3 (of 3)"));
  QVERIFY(out->endsWith("Page three text.\n"));
  // Page 2 has no text; page 4 does not exist.
  QVERIFY(m_lib->getPage({{"paper", "aaaaaaaaaaaa"}, {"page", 2}})
              ->contains("No text was extracted"));
  out = m_lib->getPage({{"paper", "aaaaaaaaaaaa"}, {"page", 4}});
  QVERIFY(!out.has_value());
  QVERIFY(out.error().contains("between 1 and 3"));
}

void TestMcpLibrary::getCitations() {
  const auto out = m_lib->getCitations({{"paper", "aaaaaa"}});
  QVERIFY(out.has_value());
  QVERIFY(out->contains("References (works this paper cites) (0 on "
                        "OpenAlex)\nNone found."));
  QVERIFY2(out->contains("- Doe, Jane & Roe, Rick (2010). A citing work. J. "
                         "Econ. [https://doi.org/10.1/x](https://doi.org/10.1/"
                         "x)"),
           qPrintable(*out));
  // No Citations row for a paper never summarized.
  QVERIFY(!m_lib->getCitations({{"paper", "bbbbbb"}}).has_value());
}

void TestMcpLibrary::paperIds() {
  QVERIFY(m_lib->getPage({{"paper", "AAAAAAAAAAAA"}, {"page", 1}}));
  auto out = m_lib->getPage({{"paper", "abc"}, {"page", 1}});
  QVERIFY(out.error().contains("too short"));
  out = m_lib->getPage({{"paper", "cccccc"}, {"page", 1}});
  QVERIFY(out.error().contains("No paper has the id"));
  out = m_lib->getPage({{"paper", "not an id"}, {"page", 1}});
  QVERIFY(out.error().contains("is not a paper id"));
}

// Switching project in HodeIA (config.json) is followed on the next call.
void TestMcpLibrary::followsProjectSwitch() {
  QVERIFY(m_lib->listPapers({})->contains("\"Lib\": 2"));
  QDir().mkpath(m_dir->filePath("Projects/Empty"));
  {
    SqliteDb db;
    QVERIFY(ProjectStore::open(db, dbPath(m_dir->path(), "Empty")));
  }
  writeConfig(m_dir->path(), "Empty");
  QVERIFY(m_lib->listPapers({})->contains("\"Empty\" has no papers"));
}

// Never create a database for a project that has none.
void TestMcpLibrary::missingProject() {
  writeConfig(m_dir->path(), "Gone");
  const auto out = m_lib->listPapers({});
  QVERIFY(!out.has_value());
  QVERIFY(out.error().contains("was not found"));
  QVERIFY(!QFile::exists(dbPath(m_dir->path(), "Gone")));
}

// Another schema version: refused, and never migrated from here.
void TestMcpLibrary::otherSchemaVersion() {
  {
    SqliteDb db;
    QVERIFY(db.open(dbPath(m_dir->path(), "Lib")));
    QVERIFY(db.exec("PRAGMA user_version = 0"));
  }
  const auto out = m_lib->listPapers({});
  QVERIFY(!out.has_value());
  QVERIFY(out.error().contains("open the project in HodeIA"));
  SqliteDb db;
  QVERIFY(db.open(dbPath(m_dir->path(), "Lib")));
  QCOMPARE(ProjectStore::schemaVersion(db), 0);
}

// Long citation lists come a page at a time, each list on its own.
void TestMcpLibrary::citationPages() {
  {
    QJsonArray citing;
    for (int i = 1; i <= 40; ++i)
      citing.append(QJsonObject{{"display_name", QString("Citing work %1").arg(i)},
                                {"publication_year", 2000 + i}});
    SqliteDb db;
    QVERIFY(db.open(dbPath(m_dir->path(), "Lib")).has_value());
    SqliteStatement up = db.prepare(
        "UPDATE Citations SET cites = ?, cites_count = 250 WHERE paper_hash = ?");
    (void)up.bind(1, QString::fromUtf8(QJsonDocument(citing).toJson(QJsonDocument::Compact)));
    (void)up.bind(2, kSummarized);
    QVERIFY(up.exec().has_value());
  }
  auto out = m_lib->getCitations({{"paper", "aaaaaa"}});
  QVERIFY(out.has_value());
  QVERIFY2(out->contains("(250 on OpenAlex, 40 listed)\nWorks 1–15 of 40:"),
           qPrintable(*out));
  QVERIFY(out->contains("Citing work 15."));
  QVERIFY(!out->contains("Citing work 16."));
  QVERIFY(out->contains("list \"cited_by\" and offset 15"));
  QVERIFY(out->contains("References (works this paper cites)")); // both

  out = m_lib->getCitations(
      {{"paper", "aaaaaa"}, {"list", "cited_by"}, {"offset", 30}, {"limit", 20}});
  QVERIFY(out->contains("Works 31–40 of 40:"));
  QVERIFY(out->contains("Citing work 40."));
  QVERIFY(!out->contains("(More:"));
  QVERIFY(!out->contains("References"));

  out = m_lib->getCitations({{"paper", "aaaaaa"}, {"list", "cited_by"}, {"offset", 40}});
  QVERIFY(out->contains("No more: the list has 40 works."));
  QVERIFY(!m_lib->getCitations({{"paper", "aaaaaa"}, {"list", "citing"}}).has_value());
}

void TestMcpLibrary::listPages() {
  auto out = m_lib->listPapers({{"limit", 1}});
  QVERIFY2(out->contains("2 paper(s), 1–1 below."), qPrintable(*out));
  QVERIFY(out->contains("[@bbbbbbbbbbbb]")); // sorted: Carlin first
  QVERIFY(!out->contains("[@aaaaaaaaaaaa]"));
  QVERIFY(out->contains("again with offset 1."));
  out = m_lib->listPapers({{"limit", 1}, {"offset", 1}});
  QVERIFY(out->contains("[@aaaaaaaaaaaa]"));
  QVERIFY(!out->contains("(More:"));
  QVERIFY(m_lib->listPapers({{"offset", 5}})->contains("No more"));
}

namespace {

QJsonObject agentSummary(const QString &title) {
  return {{"title", title},
          {"authors", QJsonArray{"Paul S. Carlin"}},
          {"journal", "Journal of Labor Economics"},
          {"year", 1989},
          {"topics", QJsonArray{"shirking", "monitoring"}},
          {"researchObjective", "Why shirking varies across employers."},
          {"methodology", "A model of monitoring tested on survey data."},
          {"coreFindingsAndSignificance", QJsonArray{"Shirking falls with x²."}},
          {"criticalLimitations", QJsonArray{"Self-reported shirking."}},
          {"citableSummary", "Shirking varies. Monitoring explains it."}};
}

} // namespace

// A summary the agent wrote is stored as HodeIA's own: listed, readable,
// registered for OpenAlex, with the agent's model as its author.
void TestMcpLibrary::saveSummary() {
  const auto out = m_lib->saveSummary({{"paper", "bbbbbbbbbbbb"},
                                       {"summary", agentSummary("Why shirking varies")},
                                       {"model", "claude-test"}});
  QVERIFY2(out.has_value(), qPrintable(out ? QString() : out.error()));
  QVERIFY(out->contains("[@bbbbbbbbbbbb] saved"));

  const auto summary = m_lib->getSummary({{"paper", "bbbbbbbbbbbb"}});
  QVERIFY2(summary.has_value(), qPrintable(summary ? QString() : summary.error()));
  QVERIFY(summary->startsWith("[@bbbbbbbbbbbb] Why shirking varies\n"));
  QVERIFY(summary->contains("Authors: Paul S. Carlin"));
  QVERIFY(summary->contains("- Shirking falls with x²."));
  QVERIFY(summary->contains("Generated by claude-test"));
  QVERIFY(m_lib->listPapers({})->contains(
      "[@bbbbbbbbbbbb] Paul S. Carlin (1989). Why shirking varies."));
  // Registered for the OpenAlex lookup (no data yet).
  QVERIFY(m_lib->getCitations({{"paper", "bbbbbbbbbbbb"}}).has_value());
}

void TestMcpLibrary::saveSummaryIncomplete() {
  QJsonObject s = agentSummary("T");
  s.remove("methodology");
  s["authors"] = QJsonArray{};
  auto out = m_lib->saveSummary({{"paper", "bbbbbbbbbbbb"}, {"summary", s}});
  QVERIFY(!out.has_value());
  QVERIFY2(out.error().contains("authors") && out.error().contains("methodology"),
           qPrintable(out.error()));
  s = agentSummary("T");
  s["year"] = 3000;
  QVERIFY(!m_lib->saveSummary({{"paper", "bbbbbbbbbbbb"}, {"summary", s}}));
  QVERIFY(!m_lib->saveSummary({{"paper", "nope"}, {"summary", agentSummary("T")}}));
  // Nothing was stored.
  QVERIFY(!m_lib->getSummary({{"paper", "bbbbbbbbbbbb"}}).has_value());
}

// An existing summary stays unless replace is true.
void TestMcpLibrary::saveSummaryReplace() {
  auto out = m_lib->saveSummary(
      {{"paper", "aaaaaaaaaaaa"}, {"summary", agentSummary("New title")}});
  QVERIFY(!out.has_value());
  QVERIFY2(out.error().contains("already has a summary (by model-x)"),
           qPrintable(out.error()));
  QVERIFY(m_lib->getSummary({{"paper", "aaaaaaaaaaaa"}})->contains("Hybrid Choice Models"));

  out = m_lib->saveSummary({{"paper", "aaaaaaaaaaaa"},
                            {"summary", agentSummary("New title")},
                            {"replace", true}});
  QVERIFY(out.has_value());
  QVERIFY(out->contains("replaced"));
  const auto summary = m_lib->getSummary({{"paper", "aaaaaaaaaaaa"}});
  QVERIFY(summary->startsWith("[@aaaaaaaaaaaa] New title\n"));
  QVERIFY(summary->contains("Generated by MCP agent")); // no model given
}

// Real embeddings: the passage about the query comes first.
void TestMcpLibrary::search() {
  const QString model = QStringLiteral(HODEIA_E5_MODEL);
  if (!QFile::exists(model))
    QSKIP("E5 model not available (Git LFS)");
  const QString dir = m_dir->filePath("search");
  QDir().mkpath(dir + "/Projects/S");
  writeConfig(dir, "S");
  {
    SqliteDb db;
    QVERIFY(ProjectStore::open(db, dbPath(dir, "S")));
    SqliteVecManager embeddings(nullptr);
    QVERIFY(embeddings.initialize(model));
    TextChunk a{"Absenteeism and peer effects: employees are absent from work "
                "more often when their co-workers are often absent. Sickness "
                "absence spreads within work teams through peer pressure and "
                "group norms about acceptable absence.",
                kSummarized, 4, 0, "Peer absence", "Smith (2020)", ""};
    TextChunk b{"Monetary policy: the central bank raised its key interest "
                "rate by half a point to bring inflation back to its target, "
                "and bond yields rose across the euro area.",
                kIngested, 0, 0, "Monetary policy", "Jones (2019)", ""};
    const QList<QByteArray> vectors = embeddings.embedPassages({a, b});
    QCOMPARE(vectors.size(), 2);
    QVERIFY(LibraryRepository(db).addChunks({a, b}, vectors));
  }
  McpLibrary lib({dir + "/config.json", dir + "/Projects", model});
  const auto out =
      lib.searchLibrary({{"query", "Are employees absent from work more often "
                                   "when their co-workers are absent?"},
                         {"k", 1}});
  QVERIFY2(out.has_value(), qPrintable(out ? QString() : out.error()));
  QVERIFY2(out->contains("[@aaaaaaaaaaaa:p5] Smith (2020) — Peer absence, p. 5"),
           qPrintable(*out));
  QVERIFY(!out->contains("central bank"));
  QVERIFY(!lib.searchLibrary({}).has_value()); // query is required

  // Restricted to the other paper: its page comes back, however far.
  const QString question =
      "Are employees absent from work more often when their co-workers are absent?";
  const auto only = lib.searchLibrary(
      {{"query", question}, {"papers", QJsonArray{QString(kIngested).left(8)}}});
  QVERIFY2(only.has_value(), qPrintable(only ? QString() : only.error()));
  QVERIFY2(only->contains("1 paper(s)") && only->contains("central bank"),
           qPrintable(*only));
  QVERIFY(!only->contains("Peer absence"));
  // An unknown paper, or not a list: an error for the agent.
  QVERIFY(!lib.searchLibrary({{"query", question}, {"papers", QJsonArray{"ffffff"}}})
               .has_value());
  QVERIFY(!lib.searchLibrary({{"query", question}, {"papers", "abc"}}).has_value());
}

void TestMcpLibrary::listProjects() {
  makeOther(m_dir->path());
  QDir().mkpath(m_dir->filePath("Projects/NoDb")); // a folder, no database
  const auto out = m_lib->listProjects({});
  QVERIFY(out.has_value());
  QVERIFY2(out->contains("2 project(s)"), qPrintable(*out));
  QVERIFY(out->contains("- Lib (open in HodeIA): 2 paper(s)."));
  QVERIFY(out->contains("- Other: 1 paper(s)."));
  QVERIFY(!out->contains("NoDb"));
}

// "project" reads another project than the one open in HodeIA, call by call.
void TestMcpLibrary::otherProject() {
  makeOther(m_dir->path());
  auto out = m_lib->listPapers({{"project", "Other"}});
  QVERIFY(out.has_value());
  QVERIFY2(out->contains("Project \"Other\": 1 paper(s)"), qPrintable(*out));
  QVERIFY(out->contains("not the one open in HodeIA \"Lib\""));
  // Without it, back to the open project, without the note.
  out = m_lib->listPapers({});
  QVERIFY(out->contains("Project \"Lib\": 2 paper(s)"));
  QVERIFY(!out->contains("not the one open"));
  // Names only, never paths; an unknown name is not created.
  out = m_lib->listPapers({{"project", "../Lib"}});
  QVERIFY(!out.has_value());
  QVERIFY(out.error().contains("is not a project name"));
  out = m_lib->listPapers({{"project", "Gone"}});
  QVERIFY(out.error().contains("No project is named \"Gone\""));
  QVERIFY(!QFile::exists(dbPath(m_dir->path(), "Gone")));
}

void TestMcpLibrary::getPageImage() {
  makeOther(m_dir->path());
  auto out = m_lib->getPageImage(
      {{"project", "Other"}, {"paper", "cccccc"}, {"page", 1}});
  QVERIFY(out.has_value());
  QCOMPARE(out->size(), 2);
  const QJsonObject text = out->at(0).toObject();
  QVERIFY(text["text"].toString().startsWith("[@cccccccccccc:p1]"));
  const QJsonObject image = out->at(1).toObject();
  QCOMPARE(image["type"].toString(), QString("image"));
  QCOMPARE(image["mimeType"].toString(), QString("image/png"));
  // Scaled down as HodeIA does for its own models.
  QImage img;
  QVERIFY(img.loadFromData(QByteArray::fromBase64(
      image["data"].toString().toLatin1())));
  QVERIFY(qint64(img.width()) * img.height() <= PageImage::kModelMaxPixels);
  QVERIFY(img.height() > 1000); // an A4 page: ~797×1128
  // A page past the end, and a paper without images.
  out = m_lib->getPageImage(
      {{"project", "Other"}, {"paper", "cccccc"}, {"page", 2}});
  QVERIFY(!out.has_value());
  QVERIFY2(out.error().contains("between 1 and 1"), qPrintable(out.error()));
  out = m_lib->getPageImage({{"paper", "aaaaaa"}, {"page", 1}});
  QVERIFY(!out.has_value());
  QVERIFY2(out.error().contains("No image of page 1"), qPrintable(out.error()));
}

// get_page says when a page's text may read badly, and points to the image.
void TestMcpLibrary::pageDoubts() {
  makeOther(m_dir->path());
  auto out = m_lib->getPage({{"project", "Other"}, {"paper", "cccccc"}, {"page", 1}});
  QVERIFY(out.has_value());
  QVERIFY2(out->contains("Check this page with get_page_image"), qPrintable(*out));
  QVERIFY(out->contains("read by OCR"));
  QVERIFY(out->contains("\"[formula]\" marks maths"));
  // A page of plain text: no note.
  out = m_lib->getPage({{"paper", "aaaaaa"}, {"page", 1}});
  QVERIFY(!out->contains("get_page_image"));
}

// A chunk that runs onto the next page: get_page says where each page's
// text really is.
void TestMcpLibrary::pageBounds() {
  {
    SqliteDb db;
    QVERIFY(ProjectStore::open(db, dbPath(m_dir->path(), "Lib")).has_value());
    const QString hash = "dddddddddddd4444444444444444444d";
    auto add = [&](int page, const QString &text, const QString &meta) {
      SqliteStatement stmt = db.prepare(
          "INSERT INTO chunks (embedding, paper_hash, page, chunk_idx, "
          "chunk_text, citation, clean_title, page_metadata) "
          "VALUES (vec_f32(?), ?, ?, ?, ?, 'T', 'T', ?)");
      (void)stmt.bind(1, QByteArray(384 * int(sizeof(float)), '\0'));
      (void)stmt.bind(2, hash);
      (void)stmt.bind(3, page);
      (void)stmt.bind(4, page);
      (void)stmt.bind(5, text);
      (void)stmt.bind(6, meta);
      QVERIFY(stmt.exec().has_value());
    };
    add(0, "Page one, and the start of page two.", R"({"page":1,"last_page":2})");
    add(2, "Page three.", R"({"page":3})");
    QVERIFY(db.exec("INSERT INTO Summaries (paper_hash, title, pages_num) "
                    "VALUES ('" + hash + "', 'd.pdf', 3)"));
  }
  auto page = [&](int n) {
    return *m_lib->getPage({{"paper", "dddddd"}, {"page", n}});
  };
  QVERIFY2(page(1).contains("the end of this text is the start of page 2"),
           qPrintable(page(1)));
  QVERIFY2(page(2).contains("at the end of the text of page 1"),
           qPrintable(page(2)));
  QVERIFY(!page(3).contains("Page boundaries"));
}

QTEST_GUILESS_MAIN(TestMcpLibrary)
// remember only proposes: get_memory serves a note once the user accepted
// it, and "project" reaches another project's memory.
void TestMcpLibrary::memory() {
  auto out = m_lib->getMemory({});
  QVERIFY(out.has_value());
  QVERIFY2(out->contains("Memory of project \"Lib\""), qPrintable(*out));
  QVERIFY(out->contains("(No note yet.)"));

  out = m_lib->remember({{"note", "Le cours vise des L2."}, {"model", "Opus"}});
  QVERIFY(out.has_value());
  QVERIFY(out->contains("Proposed for the memory of project \"Lib\""));
  out = m_lib->getMemory({});
  QVERIFY(!out->contains("Le cours vise des L2."));
  QVERIFY(out->contains("1 proposal(s) wait"));

  ProjectMemory file(m_dir->filePath("Projects/Lib/memory.md"), "Lib");
  QCOMPARE(file.proposals().size(), 1);
  QCOMPARE(file.proposals().first().author, QString("Opus"));
  QVERIFY(file.accept("Le cours vise des L2.").has_value());
  out = m_lib->getMemory({});
  QVERIFY2(out->contains("- Le cours vise des L2."), qPrintable(*out));
  QVERIFY(!out->contains("wait"));

  // Empty notes are refused; another project gets its own file.
  QVERIFY(!m_lib->remember({{"note", "  "}}).has_value());
  makeOther(m_dir->path());
  out = m_lib->remember({{"project", "Other"}, {"note", "Sondages."}});
  QVERIFY(out.has_value());
  QVERIFY(out->contains("project \"Other\""));
  QCOMPARE(ProjectMemory(m_dir->filePath("Projects/Other/memory.md"), "Other")
               .proposals()
               .first()
               .author,
           QString("MCP agent"));
  out = m_lib->getMemory({{"project", "Other"}});
  QVERIFY(out->contains("(No note yet.)"));
  QVERIFY(out->contains("not the one open in HodeIA"));

  // Asked by the user: saved at once, served without its review mark.
  out = m_lib->remember({{"note", "Cite in APA style."}, {"user_asked", true}});
  QVERIFY(out.has_value());
  QVERIFY(out->contains("Saved in the memory"));
  out = m_lib->getMemory({});
  QVERIFY2(out->contains("- Cite in APA style.\n"), qPrintable(*out));
  QVERIFY(!out->contains("saved:"));
  QCOMPARE(file.savedNotes().size(), 1);
}

#include "tst_mcplibrary.moc"
