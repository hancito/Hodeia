#pragma once

#include <QDate>
#include <QList>
#include <QString>
#include <expected>
#include <functional>

/// The memory of a project: notes on its subject, decisions and the user's
/// preferences, served to the agents at the start of their sessions.  A
/// Markdown file, Projects/<name>/memory.md, that the user may also edit by
/// hand:
///
///   # <project> — project memory
///   ## Memory                 served to the agents (anything Markdown)
///   ## Agent proposals        what agents proposed (remember), one bullet
///                             each: "- [2026-12-08, model] text"
///
/// An agent proposes: a note is served once the user moved it into Memory
/// (accept(), or by hand).  When the user explicitly asked to remember
/// something, the agent saves it at once (save()): the note goes into Memory
/// with a hidden mark, "- text <!-- saved: 2026-12-08, model -->", until the
/// user reviewed it (keep() or forget()); HodeIA shows these notes at once,
/// so a note a crafted PDF slipped in does not stay unseen.
///
/// Read when asked, never cached: HodeIA and the MCP server (another
/// process) both write it.  Each change re-reads the file under a lock file,
/// then replaces it atomically, so neither undoes the other's or the user's
/// edits.  Headings are recognized in English or French; a new file gets
/// them in `language` ("fr" or else English).
class ProjectMemory {
public:
  struct Proposal {
    QDate date;
    QString author; ///< the model that proposed it
    QString text;
  };

  /// The longest note an agent may propose (characters).
  static constexpr int kMaxProposal = 500;
  /// The most of Memory put in an agent's prompt (characters).
  static constexpr int kPromptMaxChars = 6000;

  ProjectMemory(QString filePath, QString projectName,
                QString language = QStringLiteral("en"));

  QString filePath() const { return m_path; }
  bool exists() const;

  /// The Memory section as written (without HTML comments), trimmed.
  QString memory() const;
  /// The proposals waiting for the user, in order.
  QList<Proposal> proposals() const;
  /// The notes agents saved at the user's request, not reviewed yet.
  QList<Proposal> savedNotes() const;

  /// The Memory section for an agent's prompt: at most kPromptMaxChars,
  /// cut at a line, with a note when cut.  Empty when there is none.
  QString forPrompt() const;

  /* ── Changes (each one a locked read-modify-write) ── */

  /// Add a proposal (made one paragraph: an agent cannot add a heading).
  std::expected<void, QString> propose(const QString &text,
                                       const QString &author);
  /// Save a note straight into Memory, marked as not reviewed (the user
  /// asked the agent to remember it).  Made one paragraph, as propose().
  std::expected<void, QString> save(const QString &text, const QString &author);
  /// Move the proposal whose text is @p text into Memory, as a bullet,
  /// worded @p edited when given.  By text, not position: the file may have
  /// changed since it was shown.
  std::expected<void, QString> accept(const QString &text,
                                      const QString &edited = {});
  /// A saved note reviewed: keep it (drop its mark) or remove it.
  std::expected<void, QString> keep(const QString &text);
  std::expected<void, QString> forget(const QString &text);
  /// Drop the proposal whose text is @p text.
  std::expected<void, QString> reject(const QString &text);
  /// Replace the Memory section (the window's editor).
  std::expected<void, QString> setMemory(const QString &text);

private:
  /// The file split into its parts.
  struct Parts {
    QString head;      ///< before Memory (title, comments)
    QString memory;    ///< Memory's body
    QStringList proposals; ///< the proposals' bullets, as written
    QString tail;      ///< other sections the user added, kept as they are
  };
  Parts read() const;
  QString compose(const Parts &parts) const;
  /// Run @p change on the file's parts under the lock, then write it.
  std::expected<void, QString>
  update(const std::function<std::expected<void, QString>(Parts &)> &change);

  QString m_path;
  QString m_project;
  bool m_french;
};
