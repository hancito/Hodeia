#pragma once

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>

/// Logs of the previous runs: <name>.log is the current one, <name>.1.log the
/// one before, up to <name>.<kKept>.log.
namespace LogRotation {

constexpr int kKept = 5;

inline QString pathOf(const QString &dir, const QString &name, int n) {
  return QDir(dir).filePath(
      n == 0 ? name + QStringLiteral(".log")
             : QStringLiteral("%1.%2.log").arg(name).arg(n));
}

/// Sets the log of the previous run aside.  Nothing is renamed when there is
/// none, when it is empty or when another instance still writes to it
/// (Windows): open the log for appending afterwards.
inline void rotate(const QString &dir, const QString &name) {
  const QString current = pathOf(dir, name, 0);
  if (QFileInfo(current).size() == 0)
    return;
  // Out of the way first: if this fails, the older logs stay as they are.
  const QString aside = current + QStringLiteral(".tmp");
  QFile::remove(aside);
  if (!QFile::rename(current, aside))
    return;
  QFile::remove(pathOf(dir, name, kKept));
  for (int n = kKept - 1; n >= 1; --n)
    QFile::rename(pathOf(dir, name, n), pathOf(dir, name, n + 1));
  QFile::rename(aside, pathOf(dir, name, 1));
}

} // namespace LogRotation
