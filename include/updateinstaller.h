#pragma once

#include "filedownloader.h"
#include "updatechecker.h"

#include <QObject>
#include <QString>
#include <QTimer>

/// Downloads the Windows installer of a release and runs it over this
/// install.  Only offered (canInstall) on Windows, when this executable was
/// installed by the Inno Setup installer (not a development build) and the
/// release has an installer with a SHA-256 published by GitHub.
///
/// The installer never runs unless its size and SHA-256 match.  Its download
/// (FileDownloader) is resumed after a cut or when the app was closed.  It
/// waits for this process to exit before touching its files, then starts the
/// new version (see package/windows/hodeia.iss, /HODEIAPID and /RELAUNCH).
///
/// Exposed to QML as "updateInstaller"; lives in the main thread.
class UpdateInstaller : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool canInstall READ canInstall NOTIFY changed)
  Q_PROPERTY(bool downloading READ downloading NOTIFY changed)
  Q_PROPERTY(bool ready READ ready NOTIFY changed)
  Q_PROPERTY(QString version READ version NOTIFY changed)
  Q_PROPERTY(double progress READ progress NOTIFY progressChanged)

public:
  /// @p dir receives the download.  Left-overs of this version or of an older
  /// one are removed at construction; a newer installer, complete or not, is
  /// kept: download() verifies and uses it.  @p supported: see isSupported().
  UpdateInstaller(const QString &dir, bool supported,
                  QObject *parent = nullptr);
  ~UpdateInstaller() override;

  /// True when this executable was installed by the Windows installer.
  static bool isSupported();

  bool canInstall() const;
  bool downloading() const { return m_downloader.running(); }
  bool ready() const { return m_ready; }
  QString version() const { return m_release.version; }
  double progress() const { return m_downloader.progress(); }
  QString filePath() const { return m_downloader.filePath(); }

  /// The release to install.  Ignored during a download.
  void setRelease(const UpdateChecker::Release &release);

  Q_INVOKABLE void download();
  Q_INVOKABLE void cancel();
  /// Start the downloaded installer.  Then launched() when the app must quit,
  /// or failed() (administrator rights refused...): the app stays open and the
  /// installer is kept.  Returns false when it could not be started.
  Q_INVOKABLE bool launch();

signals:
  void changed();
  void progressChanged();
  void downloaded();
  void launched();
  void failed(const QString &error);

private:
  QString installerPath() const;
  /// Delete the downloads of this version or of an older one.
  void removeLeftovers();
  /// Is the installer running, with the rights it needs?  Has it given up?
  void checkInstaller();
  void closeHandles();
  /// Drop the downloaded installer.
  void discard();
  void fail(const QString &error);

  QString m_dir;
  bool m_supported = false;
  bool m_ready = false;
  UpdateChecker::Release m_release;
  FileDownloader m_downloader;
  QTimer m_installTimer;     // runs while the installer starts
  void *m_process = nullptr; // HANDLE: the installer
  void *m_started = nullptr; // HANDLE: event it sets once started
};
