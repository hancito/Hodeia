#include "modeldownloader.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStorageInfo>

namespace {

constexpr qint64 kDiskMargin = 200LL * 1024 * 1024;

bool hasSize(const QString &path, qint64 size) {
  const QFileInfo info(path);
  return info.isFile() && info.size() == size;
}

} // namespace

ModelDownloader::ModelDownloader(const ModelCatalog::Model &model,
                                 const QString &stagingRoot,
                                 const QString &summarizersDir, QObject *parent)
    : QObject(parent), m_model(model), m_stagingRoot(stagingRoot),
      m_summarizersDir(summarizersDir) {
  connect(&m_downloader, &FileDownloader::progressChanged, this,
          &ModelDownloader::progressChanged);
  connect(&m_downloader, &FileDownloader::finished, this,
          &ModelDownloader::nextFile);
  connect(&m_downloader, &FileDownloader::failed, this, &ModelDownloader::fail);
}

ModelDownloader::~ModelDownloader() {
  m_downloader.disconnect(this);
  m_downloader.pause();
}

QString ModelDownloader::stagingDir() const {
  return m_stagingRoot + u'/' + m_model.folder;
}

QString ModelDownloader::stagedPath(const File &file) const {
  return stagingDir() + u'/' + file.name;
}

QString ModelDownloader::finalPath(const File &file) const {
  return m_summarizersDir + u'/' + m_model.folder + u'/' + file.name;
}

bool ModelDownloader::isPresent(const File &file) const {
  return hasSize(finalPath(file), file.size) ||
         hasSize(stagedPath(file), file.size);
}

qint64 ModelDownloader::receivedBytes(const File &file) const {
  return isPresent(file)
             ? file.size
             : qMin(file.size, FileDownloader::partialSize(stagedPath(file)));
}

bool ModelDownloader::isInstalled() const {
  for (const File &file : m_model.files)
    if (!hasSize(finalPath(file), file.size))
      return false;
  return true;
}

bool ModelDownloader::resumable() const {
  if (downloading() || isInstalled())
    return false;
  for (const File &file : m_model.files)
    if (QFile::exists(stagedPath(file)) ||
        FileDownloader::partialSize(stagedPath(file)) > 0)
      return true;
  return false;
}

double ModelDownloader::progress() const {
  qint64 received = 0;
  if (downloading())
    received = m_otherBytes + m_downloader.received();
  else
    for (const File &file : m_model.files)
      received += receivedBytes(file);
  const qint64 total = m_model.size();
  return total > 0 ? double(received) / double(total) : 0;
}

bool ModelDownloader::lock() {
  if (!QDir().mkpath(stagingDir()))
    return false;
  m_lock = std::make_unique<QLockFile>(stagingDir() + QStringLiteral("/lock"));
  // Only a dead process makes it stale, not a long download.
  m_lock->setStaleLockTime(0);
  return m_lock->tryLock(0);
}

void ModelDownloader::unlock() { m_lock.reset(); }

void ModelDownloader::download() {
  if (downloading())
    return;
  if (!lock()) {
    const bool taken =
        m_lock && m_lock->error() == QLockFile::LockFailedError;
    return fail(taken ? tr("The model is already being downloaded by another "
                           "HodeIA window.")
                      : tr("Cannot write in the folder %1.").arg(stagingDir()));
  }

  // For the whole model: not to fail on the second file.
  qint64 missing = 0;
  for (const File &file : m_model.files)
    missing += file.size - receivedBytes(file);
  const QStorageInfo storage(stagingDir());
  if (missing > 0 && storage.isValid() &&
      storage.bytesAvailable() - kDiskMargin < missing)
    return fail(tr("Not enough disk space to download the model."));

  nextFile();
}

void ModelDownloader::nextFile() {
  const bool started = downloading();
  for (int i = 0; i < m_model.files.size(); ++i) {
    const File &file = m_model.files[i];
    if (isPresent(file))
      continue;
    m_otherBytes = 0;
    for (int j = 0; j < m_model.files.size(); ++j)
      if (j != i)
        m_otherBytes += receivedBytes(m_model.files[j]);
    m_current = i;
    m_downloader.start({file.url, stagedPath(file), file.size, file.sha256});
    if (!started && downloading()) // start() may have failed
      emit changed();
    return;
  }
  install();
}

void ModelDownloader::install() {
  const QString folder = m_summarizersDir + u'/' + m_model.folder;
  if (!QDir().mkpath(folder))
    return fail(tr("Cannot create the folder %1.").arg(folder));
  // In reverse order: the GGUF, which makes the folder a model, comes last.
  for (auto it = m_model.files.crbegin(); it != m_model.files.crend(); ++it) {
    const QString staged = stagedPath(*it);
    const QString path = finalPath(*it);
    if (hasSize(path, it->size))
      continue;
    // On failure the verified file stays staged, for the next download().
    if ((QFile::exists(path) && !QFile::remove(path)) ||
        !QFile::rename(staged, path))
      return fail(tr("Cannot write the file %1.").arg(path));
  }
  m_current = -1;
  removeStaged();
  unlock();
  QDir().rmdir(stagingDir());
  qInfo() << "[Models] installed:" << folder;
  emit changed();
  emit progressChanged();
  emit installed(m_model.folder);
}

void ModelDownloader::removeStaged() {
  for (const File &file : m_model.files) {
    QFile::remove(stagedPath(file));
    QFile::remove(FileDownloader::partPath(stagedPath(file)));
  }
}

void ModelDownloader::pause() {
  if (!downloading())
    return;
  m_downloader.pause();
  m_current = -1;
  unlock();
  emit changed();
  emit progressChanged();
}

void ModelDownloader::cancel() {
  // Not running here: maybe in another window, whose files these are.
  if (!downloading() && (!QDir(stagingDir()).exists() || !lock())) {
    unlock();
    return;
  }
  m_downloader.cancel();
  m_current = -1;
  removeStaged();
  unlock();
  QDir().rmdir(stagingDir());
  emit changed();
  emit progressChanged();
}

void ModelDownloader::fail(const QString &error) {
  qWarning() << "[Models]" << error;
  m_current = -1;
  unlock();
  emit changed();
  emit progressChanged();
  emit failed(error);
}
