#include "projectmemorycontroller.h"

#include "apppaths.h"
#include "configmanager.h"
#include "projectmemory.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QLocale>
#include <QUrl>
#include <algorithm>

namespace {

ProjectMemory memoryOf(const ConfigManager *config) {
  const QString project = config->lastProject();
  return ProjectMemory(AppPaths::projectMemoryPath(project), project, config->language());
}

} // namespace

ProjectMemoryController::ProjectMemoryController(ConfigManager *config, QObject *parent)
    : QObject(parent), m_config(config) {
  m_settle.setSingleShot(true);
  m_settle.setInterval(200);
  connect(&m_settle, &QTimer::timeout, this, &ProjectMemoryController::reload);
  connect(&m_watcher, &QFileSystemWatcher::fileChanged, &m_settle,
          qOverload<>(&QTimer::start));
  connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_settle,
          qOverload<>(&QTimer::start));
  connect(m_config, &ConfigManager::lastProjectChanged, this, [this]() {
    // Another project: what it has to review is new to the user.
    m_proposals.clear();
    m_saved.clear();
    reload();
  });
  reload();
}

QString ProjectMemoryController::filePath() const {
  return AppPaths::projectMemoryPath(m_config->lastProject());
}

void ProjectMemoryController::watch() {
  if (!m_watcher.files().isEmpty())
    m_watcher.removePaths(m_watcher.files());
  if (!m_watcher.directories().isEmpty())
    m_watcher.removePaths(m_watcher.directories());
  const QString project = m_config->lastProject();
  if (project.isEmpty() || !AppPaths::isSafeName(project))
    return;
  const QFileInfo file(filePath());
  if (file.dir().exists())
    m_watcher.addPath(file.dir().path());
  if (file.exists())
    m_watcher.addPath(file.filePath());
}

namespace {

QVariantList toList(const QList<ProjectMemory::Proposal> &notes) {
  QVariantList list;
  for (const ProjectMemory::Proposal &p : notes)
    list.append(QVariantMap{
        {"text", p.text},
        {"author", p.author},
        {"date", p.date.isValid() ? QLocale().toString(p.date, QLocale::ShortFormat)
                                  : QString()}});
  return list;
}

/// Whether @p now holds a note @p before did not.
bool hasNew(const QVariantList &now, const QVariantList &before) {
  return std::ranges::any_of(now, [&](const QVariant &n) {
    const QString text = n.toMap().value("text").toString();
    return std::ranges::none_of(before, [&](const QVariant &b) {
      return b.toMap().value("text").toString() == text;
    });
  });
}

} // namespace

void ProjectMemoryController::reload() {
  const QString project = m_config->lastProject();
  QString memory;
  QVariantList proposals, saved;
  if (!project.isEmpty() && AppPaths::isSafeName(project)) {
    const ProjectMemory file = memoryOf(m_config);
    memory = file.memory();
    proposals = toList(file.proposals());
    saved = toList(file.savedNotes());
  }
  watch();
  if (memory == m_memory && proposals == m_proposals && saved == m_saved)
    return;
  const bool review = hasNew(proposals, m_proposals) || hasNew(saved, m_saved);
  m_memory = memory;
  m_proposals = proposals;
  m_saved = saved;
  emit changed();
  if (review)
    emit needsReview();
}

QString ProjectMemoryController::saveMemory(const QString &text) {
  ProjectMemory file = memoryOf(m_config);
  if (auto r = file.setMemory(text); !r)
    return tr("The memory could not be saved: %1").arg(r.error());
  reload();
  return {};
}

QString ProjectMemoryController::accept(const QString &text, const QString &edited) {
  ProjectMemory file = memoryOf(m_config);
  if (auto r = file.accept(text, edited); !r)
    return tr("The note could not be added: %1").arg(r.error());
  reload();
  return {};
}

QString ProjectMemoryController::reject(const QString &text) {
  ProjectMemory file = memoryOf(m_config);
  if (auto r = file.reject(text); !r)
    return tr("The proposal could not be removed: %1").arg(r.error());
  reload();
  return {};
}

QString ProjectMemoryController::keep(const QString &text) {
  ProjectMemory file = memoryOf(m_config);
  if (auto r = file.keep(text); !r)
    return tr("The note could not be kept: %1").arg(r.error());
  reload();
  return {};
}

QString ProjectMemoryController::forget(const QString &text) {
  ProjectMemory file = memoryOf(m_config);
  if (auto r = file.forget(text); !r)
    return tr("The note could not be removed: %1").arg(r.error());
  reload();
  return {};
}

QString ProjectMemoryController::openInEditor() {
  ProjectMemory file = memoryOf(m_config);
  if (!file.exists())
    if (auto r = file.setMemory(file.memory()); !r) // makes the file
      return tr("The memory file could not be created: %1").arg(r.error());
  if (!QDesktopServices::openUrl(QUrl::fromLocalFile(file.filePath())))
    return tr("No application opens %1.").arg(file.filePath());
  reload();
  return {};
}
