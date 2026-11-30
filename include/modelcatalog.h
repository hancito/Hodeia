#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QUrl>

/// The models HodeIA can download by itself.  Their size and SHA-256 are part
/// of the app: what is installed is exactly what was published.
namespace ModelCatalog {

struct File {
  QString name; // in the model's folder
  QUrl url;
  qint64 size = 0;
  QByteArray sha256; // hexadecimal
};

struct Model {
  QString folder; // in Models/Summarizers, also the name shown
  QList<File> files;

  qint64 size() const;
};

/// Qwen3.5-0.8B and its mmproj, from the GitHub release "models-1".  That
/// release is immutable and must never be deleted: every installed version
/// downloads from it.  Another model goes to a new release (models-2...).
Model defaultModel();

} // namespace ModelCatalog
