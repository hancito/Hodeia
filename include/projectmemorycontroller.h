#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>
#include <QVariantList>

class ConfigManager;

/// The active project's memory for QML (projectMemoryController): the notes
/// served to the agents, and the agents' proposals to validate or reject
/// (ProjectMemory, Projects/<name>/memory.md).
///
/// The file is watched: a proposal written by an agent through the MCP
/// server (another process), or a change made in a text editor, shows at
/// once.  Follows the active project.
class ProjectMemoryController : public QObject {
  Q_OBJECT
  /// The Memory section, as written.
  Q_PROPERTY(QString memory READ memory NOTIFY changed)
  /// The proposals waiting: {text, author, date}.
  Q_PROPERTY(QVariantList proposals READ proposals NOTIFY changed)
  /// The notes agents saved at the user's request, not reviewed yet:
  /// {text, author, date}.
  Q_PROPERTY(QVariantList savedNotes READ savedNotes NOTIFY changed)
  /// The file, for the user (it may not exist yet).
  Q_PROPERTY(QString filePath READ filePath NOTIFY changed)

public:
  explicit ProjectMemoryController(ConfigManager *config, QObject *parent = nullptr);

  QString memory() const { return m_memory; }
  QVariantList proposals() const { return m_proposals; }
  QVariantList savedNotes() const { return m_saved; }
  QString filePath() const;

  /// Read the file again.
  Q_INVOKABLE void reload();
  /// Replace the Memory section.  An error message, or "".
  Q_INVOKABLE QString saveMemory(const QString &text);
  /// Move a proposal into Memory (worded @p edited when given) / drop it,
  /// named by its text.  An error message, or "".
  Q_INVOKABLE QString accept(const QString &text, const QString &edited = {});
  Q_INVOKABLE QString reject(const QString &text);
  /// A note an agent saved: keep it, or remove it from Memory.
  Q_INVOKABLE QString keep(const QString &text);
  Q_INVOKABLE QString forget(const QString &text);
  /// Open memory.md in the user's text editor (made first if missing).
  Q_INVOKABLE QString openInEditor();

signals:
  void changed();
  /// An agent proposed or saved notes: something new for the user to look
  /// at (also when a project with notes to review is opened).
  void needsReview();

private:
  /// Watch the project's folder and file (a file replaced by a rename is a
  /// new file for the watcher).
  void watch();

  ConfigManager *m_config;
  QFileSystemWatcher m_watcher;
  QTimer m_settle; ///< writes come in bursts: read once they settled
  QString m_memory;
  QVariantList m_proposals;
  QVariantList m_saved;
};
