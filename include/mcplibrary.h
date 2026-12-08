#pragma once

#include "sqlitedb.h"
#include "zoterosource.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <expected>
#include <memory>
#include <optional>

class McpServer;
class SqliteVecManager;

/// The MCP tools over the user's library: the projects, and in one of them
/// (the one open in HodeIA unless a call names another, "project"): search,
/// list, summary, page text and image, citations (read-only), and saving a
/// summary the agent wrote (the only write).
///
/// Runs in the `Hodeia --mcp` process, next to a possibly open GUI app:
///  - the settings are only read (config.json, at every call, so a project
///    switch in HodeIA is followed without restarting the agent);
///  - the project database is opened as is, never created nor migrated
///    (HodeIA does that when it opens the project);
///  - the E5 embedding model is loaded on the first search only.
///
/// Papers are named by a short id (the start of their hash) shown as
/// "[@95f8ed154398]", pages as "[@95f8ed154398:p12]" (CitationFormat).
class McpLibrary {
public:
  struct Paths {
    QString configFile;     ///< config.json (lastProject)
    QString projectsRoot;   ///< Projects/<name>/<name>.db
    QString embeddingModel; ///< E5 .gguf (empty: search unavailable)
  };
  /// The app's real locations (AppPaths).
  static Paths defaultPaths();

  explicit McpLibrary(Paths paths);
  ~McpLibrary();

  /// Expose the tools on `server`.
  void registerTools(McpServer &server);

  /* Tools — the text for the model, or an error message for it. */
  std::expected<QString, QString> searchLibrary(const QJsonObject &args);
  std::expected<QString, QString> listPapers(const QJsonObject &args);
  std::expected<QString, QString> getSummary(const QJsonObject &args);
  std::expected<QString, QString> getPage(const QJsonObject &args);
  /// The image of a page (the one HodeIA shows), to check a text that reads
  /// badly: OCR, maths, tables, figures.  MCP content: a text and an image.
  std::expected<QJsonArray, QString> getPageImage(const QJsonObject &args);
  /// The projects, with their paper count and the one open in HodeIA.
  std::expected<QString, QString> listProjects(const QJsonObject &args);
  /// The project's memory (memory.md): the notes the user validated.
  std::expected<QString, QString> getMemory(const QJsonObject &args);
  /// Propose a note for the project's memory; the user validates it in
  /// HodeIA before it is served.
  std::expected<QString, QString> remember(const QJsonObject &args);
  std::expected<QString, QString> getCitations(const QJsonObject &args);
  /// Store a summary the agent wrote (HodeIA's summary fields).  An existing
  /// summary is only replaced with "replace": true.
  std::expected<QString, QString> saveSummary(const QJsonObject &args);

private:
  /// HodeIA's output language (config.json), for the summaries.
  QString outputLanguage() const;
  /// Read config.json: the project open in HodeIA, zoteroPriority.
  std::expected<void, QString> readConfig();
  /// Open the database of the project a call names ("project"), else of the
  /// one open in HodeIA (reopened when it changed since the last call).
  std::expected<void, QString> openProject(const QJsonObject &args);
  /// "" for the project open in HodeIA, else a sentence saying which
  /// project the answer comes from, and how to cite it.
  QString otherProjectNote() const;
  /// Full hash of the paper an id names (a hash prefix, possibly written as
  /// a mark "[@id]" or "[@id:p3]").
  std::expected<QString, QString> resolvePaper(const QString &id);
  /// "Authors (year) — Title" of a paper.
  QString label(const QString &paperHash);
  /// The same from the title and citation its chunks carry.
  QString label(const QString &paperHash, const QString &cleanTitle,
                const QString &citation);
  /// Zotero's metadata by paper hash when they take precedence
  /// (zoteroPriority), else empty.
  QHash<QString, ZoteroMeta> zoteroMeta();
  /// The same for one paper (nullopt: none, or not taking precedence).
  std::optional<ZoteroMeta> zoteroMeta(const QString &paperHash);

  Paths m_paths;
  SqliteDb m_db;
  QString m_project; ///< project whose database is open
  QString m_activeProject; ///< project open in HodeIA (config.json)
  bool m_zoteroPriority = false; ///< config.json, read at each call
  QString m_language;            ///< HodeIA's interface language (config.json)
  std::unique_ptr<SqliteVecManager> m_embeddings;
  bool m_modelLoaded = false;
};
