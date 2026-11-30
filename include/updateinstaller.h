#pragma once

#include "updatechecker.h"

#include <QCryptographicHash>
#include <QFile>
#include <QObject>
#include <QPointer>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;

/// Downloads the Windows installer of a release and runs it over this
/// install.  Only offered (canInstall) on Windows, when this executable was
/// installed by the Inno Setup installer (not a development build) and the
/// release has an installer with a SHA-256 published by GitHub.
///
/// The installer never runs unless its size and SHA-256 match.  It waits for
/// this process to exit before touching its files, then starts the new
/// version (see package/windows/hodeia.iss, /HODEIAPID and /RELAUNCH).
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
  /// @p dir receives the download; it is emptied at construction (left-over
  /// of a previous update).  @p supported: see isSupported().
  UpdateInstaller(const QString &dir, bool supported,
                  QObject *parent = nullptr);
  ~UpdateInstaller() override;

  /// True when this executable was installed by the Windows installer.
  static bool isSupported();

  bool canInstall() const;
  bool downloading() const { return !m_reply.isNull(); }
  bool ready() const { return m_ready; }
  QString version() const { return m_release.version; }
  double progress() const { return m_progress; }
  QString filePath() const { return m_file.fileName(); }

  /// The release to install.  Ignored during a download.
  void setRelease(const UpdateChecker::Release &release);

  Q_INVOKABLE void download();
  Q_INVOKABLE void cancel();
  /// Start the downloaded installer; the app must quit when this returns
  /// true.  On false, failed() was emitted.
  Q_INVOKABLE bool launch();

signals:
  void changed();
  void progressChanged();
  void downloaded();
  void failed(const QString &error);

private:
  void readChunk();
  void onFinished();
  /// Drop the request and the file.
  void discard();
  void fail(const QString &error);

  QString m_dir;
  bool m_supported = false;
  bool m_ready = false;
  double m_progress = 0;
  qint64 m_received = 0;
  UpdateChecker::Release m_release;
  QFile m_file;
  QCryptographicHash m_hash{QCryptographicHash::Sha256};
  QNetworkAccessManager *m_network = nullptr;
  QPointer<QNetworkReply> m_reply;
};
