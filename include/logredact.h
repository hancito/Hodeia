#pragma once

#include <QByteArray>
#include <QFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <QString>

/// Secrets kept out of the logs (S4): an OpenAlex request is logged with its
/// URL, which carried the API key.  Applied to every log line, and once to
/// the logs written before.
namespace LogRedact {

/// @p text with the values of key parameters ("api_key=...", "key=...",
/// "token=...") and of "Bearer ..." / "x-api-key: ..." replaced by "***".
inline QString apply(const QString &text) {
  if (!text.contains(u'=') && !text.contains(QLatin1String("Bearer"), Qt::CaseInsensitive) &&
      !text.contains(QLatin1String("api-key"), Qt::CaseInsensitive))
    return text;
  static const QRegularExpression param(
      QStringLiteral("\\b((?:api_?key|key|access_token|token)=)[^&\\s\"'<>]+"),
      QRegularExpression::CaseInsensitiveOption);
  static const QRegularExpression header(
      QStringLiteral("\\b((?:Bearer\\s+|x-api-key:\\s*))[A-Za-z0-9._~+/=-]+"),
      QRegularExpression::CaseInsensitiveOption);
  QString out = text;
  out.replace(param, QStringLiteral("\\1***"));
  out.replace(header, QStringLiteral("\\1***"));
  return out;
}

/// Readable and writable by the user only (Linux, macOS: 0600).  Windows
/// keeps its ACLs: the per-user folders are already private.
inline void restrictToOwner(const QString &path) {
  QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
}

/// Rewrite the log @p path without its secrets, if it has any, and make it
/// private.  A log another instance still writes to (Windows) is left as it
/// is.
inline void scrubFile(const QString &path) {
  QFile in(path);
  if (!in.exists())
    return;
  restrictToOwner(path);
  if (!in.open(QIODevice::ReadOnly))
    return;
  const QString text = QString::fromUtf8(in.readAll());
  in.close();
  const QString clean = apply(text);
  if (clean == text)
    return;
  QSaveFile out(path);
  if (!out.open(QIODevice::WriteOnly))
    return;
  out.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
  out.write(clean.toUtf8());
  out.commit();
}

} // namespace LogRedact
