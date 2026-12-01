#include "updateinstaller.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QStorageInfo>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {

constexpr int kStallTimeoutMs = 60000; // without receiving anything
constexpr qint64 kDiskMargin = 200LL * 1024 * 1024;

#ifdef Q_OS_WIN
// Inno Setup's uninstall entry (AppId in package/windows/hodeia.iss).
constexpr auto kUninstallKey =
    L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\"
    L"{38F668CB-CEA6-49F6-B83A-DB655A80D71F}_is1";

// Not QSettings: it creates the key it reads, and the installer would take
// an empty one for a previous install.
QString installLocation(HKEY root) {
  wchar_t value[1024];
  DWORD size = sizeof(value);
  if (RegGetValueW(root, kUninstallKey, L"InstallLocation",
                   RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, value,
                   &size) != ERROR_SUCCESS)
    return {};
  return QString::fromWCharArray(value); // always null-terminated
}

bool installedUnder(HKEY root) {
  const QString location = installLocation(root);
  if (location.isEmpty())
    return false;
  const QString installed = QDir(location).canonicalPath();
  const QString running =
      QDir(QCoreApplication::applicationDirPath()).canonicalPath();
  return !installed.isEmpty() &&
         installed.compare(running, Qt::CaseInsensitive) == 0;
}
#endif

} // namespace

UpdateInstaller::UpdateInstaller(const QString &dir, bool supported,
                                 QObject *parent)
    : QObject(parent), m_dir(dir), m_supported(supported),
      m_network(new QNetworkAccessManager(this)) {
  // Only our own files: never the whole folder.
  if (m_supported)
    for (const QString &name : QDir(m_dir).entryList(
             {QStringLiteral("Hodeia-*-x64.exe")}, QDir::Files))
      QFile::remove(m_dir + u'/' + name);
}

UpdateInstaller::~UpdateInstaller() {
  // The installer that was launched (m_ready) must stay.
  if (downloading())
    discard();
}

bool UpdateInstaller::isSupported() {
#ifdef Q_OS_WIN
  return installedUnder(HKEY_CURRENT_USER) ||
         installedUnder(HKEY_LOCAL_MACHINE);
#else
  return false;
#endif
}

bool UpdateInstaller::canInstall() const {
  return m_supported && !m_release.installerUrl.isEmpty();
}

void UpdateInstaller::setRelease(const UpdateChecker::Release &release) {
  if (downloading())
    return;
  // Already downloaded: keep it (same bytes), else start over.
  if (m_ready && release.installerSha256 != m_release.installerSha256)
    discard();
  m_release = release;
  emit changed();
}

void UpdateInstaller::download() {
  if (!canInstall() || downloading() || m_ready)
    return;

  if (!QDir().mkpath(m_dir))
    return fail(tr("Cannot create the folder %1.").arg(m_dir));
  const QStorageInfo storage(m_dir);
  if (storage.isValid() &&
      storage.bytesAvailable() < m_release.installerSize + kDiskMargin)
    return fail(tr("Not enough disk space to download the update."));

  m_file.setFileName(m_dir + QStringLiteral("/Hodeia-%1-x64.exe").arg(m_release.version));
  if (!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    return fail(tr("Cannot write the update: %1").arg(m_file.errorString()));

  m_hash.reset();
  m_received = 0;
  m_progress = 0;

  QNetworkRequest request{QUrl(m_release.installerUrl)};
  request.setHeader(QNetworkRequest::UserAgentHeader,
                    QStringLiteral("HodeIA"));
  request.setTransferTimeout(kStallTimeoutMs);
  m_reply = m_network->get(request);
  connect(m_reply, &QNetworkReply::readyRead, this,
          &UpdateInstaller::readChunk);
  connect(m_reply, &QNetworkReply::finished, this,
          &UpdateInstaller::onFinished);
  emit progressChanged();
  emit changed();
}

void UpdateInstaller::readChunk() {
  if (!m_reply)
    return;
  const QByteArray data = m_reply->readAll();
  m_received += data.size();
  if (m_received > m_release.installerSize)
    return fail(tr("The downloaded update is not the published file."));
  if (m_file.write(data) != data.size())
    return fail(tr("Cannot write the update: %1").arg(m_file.errorString()));
  m_hash.addData(data);

  // One notification per 0.1 %, not per packet.
  const double progress = double(m_received) / double(m_release.installerSize);
  if (progress - m_progress >= 0.001 || m_received == m_release.installerSize) {
    m_progress = progress;
    emit progressChanged();
  }
}

void UpdateInstaller::onFinished() {
  if (!m_reply)
    return;
  const int status =
      m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  if (m_reply->error() != QNetworkReply::NoError || status != 200)
    return fail(tr("The download failed: %1").arg(m_reply->errorString()));
  readChunk();
  if (!m_reply)
    return; // readChunk() failed
  if (!m_file.flush())
    return fail(tr("Cannot write the update: %1").arg(m_file.errorString()));
  if (m_received != m_release.installerSize ||
      m_hash.result().toHex() != m_release.installerSha256)
    return fail(tr("The downloaded update is not the published file."));

  m_file.close();
  m_reply->deleteLater();
  m_reply = nullptr;
  m_ready = true;
  qInfo() << "[Update] downloaded and verified:" << m_file.fileName();
  emit changed();
  emit downloaded();
}

void UpdateInstaller::discard() {
  if (m_reply) {
    m_reply->disconnect(this);
    m_reply->abort();
    m_reply->deleteLater();
    m_reply = nullptr;
  }
  m_file.close();
  if (!m_file.fileName().isEmpty())
    m_file.remove();
  m_ready = false;
}

void UpdateInstaller::cancel() {
  if (!downloading())
    return;
  discard();
  emit changed();
}

void UpdateInstaller::fail(const QString &error) {
  qWarning() << "[Update]" << error;
  discard();
  emit changed();
  emit failed(error);
}

bool UpdateInstaller::launch() {
  if (!m_ready)
    return false;
#ifdef Q_OS_WIN
  // Same install mode as the running copy (an all-users one asks for UAC).
  const QString mode = installedUnder(HKEY_CURRENT_USER)
                           ? QStringLiteral("/CURRENTUSER")
                           : QStringLiteral("/ALLUSERS");
  QProcess setup;
  setup.setProgram(m_file.fileName());
  setup.setArguments({QStringLiteral("/SP-"), QStringLiteral("/SILENT"),
                      QStringLiteral("/NORESTART"), mode,
                      QStringLiteral("/RELAUNCH=1"),
                      QStringLiteral("/HODEIAPID=%1")
                          .arg(QCoreApplication::applicationPid())});
  // Not the install folder: it would be locked during its replacement.
  setup.setWorkingDirectory(m_dir);
  if (setup.startDetached())
    return true;
  fail(tr("Cannot start the installer: %1").arg(setup.errorString()));
  return false;
#else
  return false;
#endif
}
