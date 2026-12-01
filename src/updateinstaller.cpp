#include "updateinstaller.h"

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QRegularExpression>
#include <QUrl>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// After windows.h.
#include <sddl.h>
#endif

namespace {

constexpr int kLeftoverRetryMs = 30000;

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
  QDir dir(QCoreApplication::applicationDirPath());
  // The previous version, run from where an interrupted update left it.
  if (dir.dirName() == QLatin1String("Hodeia.previous"))
    dir.cdUp();
  const QString running = dir.canonicalPath();
  return !installed.isEmpty() &&
         installed.compare(running, Qt::CaseInsensitive) == 0;
}

// Event the installer sets once started (hodeia.iss, SignalApp).  It may run
// under another account (an administrator's): anyone may set it.
HANDLE createStartedEvent() {
  SECURITY_ATTRIBUTES attributes{sizeof(attributes), nullptr, FALSE};
  if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
          L"D:(A;;GA;;;OW)(A;;0x0002;;;WD)", SDDL_REVISION_1,
          &attributes.lpSecurityDescriptor, nullptr))
    return nullptr;
  const QString name = QStringLiteral("Local\\HodeiaUpdate-%1")
                           .arg(QCoreApplication::applicationPid());
  const HANDLE event =
      CreateEventW(&attributes, TRUE, FALSE,
                   reinterpret_cast<const wchar_t *>(name.utf16()));
  LocalFree(attributes.lpSecurityDescriptor);
  return event;
}
#endif

} // namespace

UpdateInstaller::UpdateInstaller(const QString &dir, bool supported,
                                 QObject *parent)
    : QObject(parent), m_dir(dir), m_supported(supported) {
  connect(&m_downloader, &FileDownloader::progressChanged, this,
          &UpdateInstaller::progressChanged);
  connect(&m_downloader, &FileDownloader::finished, this, [this]() {
    m_ready = true;
    emit changed();
    emit downloaded();
  });
  connect(&m_downloader, &FileDownloader::failed, this,
          &UpdateInstaller::fail);
  m_installTimer.setInterval(100);
  connect(&m_installTimer, &QTimer::timeout, this,
          &UpdateInstaller::checkInstaller);
  if (!m_supported)
    return;
  removeLeftovers();
  // Just updated: the installer that started us was still running.
  QTimer::singleShot(kLeftoverRetryMs, this,
                     &UpdateInstaller::removeLeftovers);
}

void UpdateInstaller::removeLeftovers() {
  // Only our own files: never the whole folder.
  static const QRegularExpression re(
      QStringLiteral("^Hodeia-(.+)-x64\\.exe(\\.part)?$"));
  for (const QString &name : QDir(m_dir).entryList(QDir::Files)) {
    const auto m = re.match(name);
    if (m.hasMatch() &&
        UpdateChecker::compareVersions(
            m.captured(1), QCoreApplication::applicationVersion()) <= 0)
      QFile::remove(m_dir + u'/' + name);
  }
}

// The installer that was launched must stay, and so must the .part.
UpdateInstaller::~UpdateInstaller() {
  m_downloader.disconnect(this);
  closeHandles();
}

QString UpdateInstaller::installerPath() const {
  return m_dir + QStringLiteral("/Hodeia-%1-x64.exe").arg(m_release.version);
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
  // The downloads of other versions will never be used.
  if (canInstall()) {
    const QString file = QFileInfo(installerPath()).fileName();
    for (const QString &name : QDir(m_dir).entryList(
             {QStringLiteral("Hodeia-*-x64.exe"),
              QStringLiteral("Hodeia-*-x64.exe.part")},
             QDir::Files))
      if (name != file && name != FileDownloader::partPath(file))
        QFile::remove(m_dir + u'/' + name);
  }
  emit changed();
}

void UpdateInstaller::download() {
  if (!canInstall() || downloading() || m_ready)
    return;
  // Downloaded in a previous session: verified again, as a complete .part.
  const QString path = installerPath();
  if (QFile::exists(path)) {
    const QString part = FileDownloader::partPath(path);
    QFile::remove(part);
    QFile::rename(path, part);
  }
  m_downloader.start({QUrl(m_release.installerUrl), path,
                      m_release.installerSize, m_release.installerSha256});
  if (downloading()) // start() may have failed
    emit changed();
}

void UpdateInstaller::discard() {
  QFile::remove(filePath());
  m_ready = false;
}

void UpdateInstaller::cancel() {
  if (!downloading())
    return;
  m_downloader.cancel();
  emit changed();
}

void UpdateInstaller::fail(const QString &error) {
  qWarning() << "[Update]" << error;
  emit changed();
  emit failed(error);
}

bool UpdateInstaller::launch() {
  if (!m_ready || m_installTimer.isActive())
    return false;
#ifdef Q_OS_WIN
  closeHandles();
  m_started = createStartedEvent();
  // Same install mode as the running copy (an all-users one asks for UAC).
  const QString mode = installedUnder(HKEY_CURRENT_USER)
                           ? QStringLiteral("/CURRENTUSER")
                           : QStringLiteral("/ALLUSERS");
  QProcess setup;
  setup.setProgram(filePath());
  setup.setArguments({QStringLiteral("/SP-"), QStringLiteral("/SILENT"),
                      QStringLiteral("/NORESTART"),
                      QStringLiteral("/NOCANCEL"), mode,
                      QStringLiteral("/RELAUNCH=1"),
                      QStringLiteral("/HODEIAPID=%1")
                          .arg(QCoreApplication::applicationPid())});
  // Not the install folder: it would be locked during its replacement.
  setup.setWorkingDirectory(m_dir);
  qint64 pid = 0;
  if (m_started && setup.startDetached(&pid))
    m_process = OpenProcess(SYNCHRONIZE, FALSE, DWORD(pid));
  if (!m_process) {
    closeHandles();
    fail(tr("Cannot start the installer: %1").arg(setup.errorString()));
    return false;
  }
  m_installTimer.start();
  return true;
#else
  return false;
#endif
}

void UpdateInstaller::checkInstaller() {
#ifdef Q_OS_WIN
  if (WaitForSingleObject(m_started, 0) == WAIT_OBJECT_0) {
    m_installTimer.stop();
    closeHandles();
    emit launched();
  } else if (WaitForSingleObject(m_process, 0) == WAIT_OBJECT_0) {
    m_installTimer.stop();
    closeHandles();
    fail(tr("The installation was canceled. The update is kept: check for "
            "updates to install it later."));
  }
#endif
}

void UpdateInstaller::closeHandles() {
#ifdef Q_OS_WIN
  for (void **handle : {&m_process, &m_started}) {
    if (*handle)
      CloseHandle(*handle);
    *handle = nullptr;
  }
#endif
}
