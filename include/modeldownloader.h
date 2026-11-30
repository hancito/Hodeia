#pragma once

#include "filedownloader.h"
#include "modelcatalog.h"

#include <QLockFile>
#include <QObject>
#include <QString>

#include <memory>

/// Downloads a model of the catalog (the GGUF and its mmproj) as one download
/// with one progress, then installs it in Models/Summarizers.
///
/// The files are downloaded to a folder of their own (stagingRoot/<folder>),
/// and moved to the model's folder only once all of them are verified: the
/// app never lists half a model.  A file already in the model's folder with
/// the right size is kept and not downloaded again.
///
/// An interrupted download (network, pause(), app closed) stays in the
/// staging folder: resumable() is then true, also at the next start.
///
/// Exposed to QML as "modelDownloader"; lives in the main thread.
class ModelDownloader : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString name READ name CONSTANT)
  /// In bytes (double: QML has no 64-bit integer).
  Q_PROPERTY(double totalBytes READ totalBytes CONSTANT)
  Q_PROPERTY(bool downloading READ downloading NOTIFY changed)
  Q_PROPERTY(bool resumable READ resumable NOTIFY changed)
  Q_PROPERTY(double progress READ progress NOTIFY progressChanged)

public:
  /// @p stagingRoot must be on the same disk as @p summarizersDir.
  ModelDownloader(const ModelCatalog::Model &model, const QString &stagingRoot,
                  const QString &summarizersDir, QObject *parent = nullptr);
  /// Keeps what a running download received.
  ~ModelDownloader() override;

  QString name() const { return m_model.folder; }
  double totalBytes() const { return double(m_model.size()); }
  bool downloading() const { return m_current >= 0; }
  /// Part of the model was downloaded, and waits for download().
  bool resumable() const;
  /// Of the whole model, what is already there included.
  double progress() const;
  /// All the files are in the model's folder.
  Q_INVOKABLE bool isInstalled() const;

  /// Start or resume.  Ends with installed() or failed(), unless paused or
  /// canceled; either may be emitted before this returns.
  Q_INVOKABLE void download();
  /// Stop, keeping what was received.
  Q_INVOKABLE void pause();
  /// Stop and forget what was received; also drops a resumable download.
  Q_INVOKABLE void cancel();

signals:
  void changed();
  void progressChanged();
  void installed(const QString &name);
  void failed(const QString &error);

private:
  using File = ModelCatalog::File;

  QString stagingDir() const;
  QString stagedPath(const File &file) const;
  QString finalPath(const File &file) const;
  /// The file is in the model's folder, or staged (then verified).
  bool isPresent(const File &file) const;
  qint64 receivedBytes(const File &file) const;
  bool lock();
  void unlock();
  void nextFile();
  void install();
  void removeStaged();
  void fail(const QString &error);

  ModelCatalog::Model m_model;
  QString m_stagingRoot;
  QString m_summarizersDir;
  FileDownloader m_downloader;
  int m_current = -1;     // index of the file being downloaded
  qint64 m_otherBytes = 0; // received of the other files
  /// Two HodeIA must not write the same .part.
  std::unique_ptr<QLockFile> m_lock;
};
