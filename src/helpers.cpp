#include "helpers.h"

#include "apppaths.h"
#include "agentbackend.h"
#include "anthropicapi.h"
#include "configmanager.h"
#include "conversationformat.h"
#include "database.h"
#include "metadataresolver.h"
#include "notifier.h"
#include "pdfexport.h"
#include "remotebackend.h"
#include "summaryformat.h"
#include "zoterorepository.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextList>
#include <QThreadPool>
#include <QUrl>

/* ── Constructor / Destructor ────────────────────────────────── */

Helpers::Helpers(ConfigManager *config, QObject *parent)
    : QObject(parent), m_config(config) {
  m_networkManager = new QNetworkAccessManager(this);

  QObject::connect(m_config, &ConfigManager::activeBackendChanged, this,
                   &Helpers::loadActiveBackendModels);

  refreshLocalModelList();
  // The models of the active backend are loaded by the toolbar when it is
  // ready (MyToolBar): loading them here too would start an agent twice.
}

Helpers::~Helpers() {
  // A model copy or an agent listing still running would call back into a
  // destroyed object (quitting during a copy): stop the copy, wait for both.
  m_closing = true;
  m_pool.waitForDone();
}

/* ── Summaries ───────────────────────────────────────────────── */

namespace {

/// Zotero's metadata by paper hash, or nothing when they do not apply.
QHash<QString, ZoteroMeta> zoteroMetaFor(DatabaseManager *database,
                                         bool zoteroPriority) {
  if (!zoteroPriority || !database || !database->isOpen())
    return {};
  return ZoteroRepository(database->db()).metaByHash();
}

} // namespace

QString Helpers::summaryToHtml(const QString &json, const QString &paperHash,
                               bool zoteroPriority) const {
  PaperSummary summary = SummaryFormat::parseJson(json);
  const auto zotero = zoteroMetaFor(m_database, zoteroPriority && !paperHash.isEmpty());
  if (const auto it = zotero.constFind(paperHash); it != zotero.constEnd())
    MetadataResolver::applyZotero(summary, *it);
  return SummaryFormat::toHtml(summary);
}

QString Helpers::markdownToHtml(const QString &markdown) const {
  QTextDocument doc;
  doc.setMarkdown(markdown);

  // No image: the text comes from a model, an agent or OpenAlex, and the view
  // would load "![](https://server/?d=<data>)" as soon as it is shown, sending
  // data out without a click (S12).  Markdown images and inline <img> alike
  // become image fragments, replaced (from the end, so positions stay valid)
  // by a plain "[image]": the answer may refer to it.
  QList<QPair<int, int>> images;
  for (QTextBlock block = doc.begin(); block.isValid(); block = block.next())
    for (auto it = block.begin(); !it.atEnd(); ++it)
      if (it.fragment().charFormat().isImageFormat())
        images.append({it.fragment().position(), it.fragment().length()});
  for (auto it = images.crbegin(); it != images.crend(); ++it) {
    QTextCursor c(&doc);
    c.setPosition(it->first);
    c.setPosition(it->first + it->second, QTextCursor::KeepAnchor);
    c.insertText(tr("[image]"), QTextCharFormat());
  }

  // Spacing in px.  Paragraph/heading margins collapse with the next block's
  // top margin, so each block only needs one side set.
  constexpr qreal paragraphGap = 10;
  constexpr qreal headingTop = 18;
  constexpr qreal headingBottom = 6;
  constexpr qreal listItemGap = 4;
  constexpr qreal lineHeight = 120; // percent

  QTextCursor cursor(&doc);
  for (QTextBlock block = doc.begin(); block.isValid(); block = block.next()) {
    QTextBlockFormat fmt = block.blockFormat();
    const bool inList = block.textList() != nullptr;
    const bool nextInList =
        block.next().isValid() && block.next().textList() != nullptr;
    if (fmt.headingLevel() > 0) {
      fmt.setTopMargin(headingTop);
      fmt.setBottomMargin(headingBottom);
    } else if (inList) {
      fmt.setBottomMargin(nextInList ? listItemGap : paragraphGap);
    } else if (!fmt.hasProperty(QTextFormat::BlockCodeFence)) {
      fmt.setBottomMargin(paragraphGap);
    }
    fmt.setLineHeight(lineHeight, QTextBlockFormat::ProportionalHeight);
    cursor.setPosition(block.position());
    cursor.setBlockFormat(fmt);
  }

  // toHtml() writes the document's default font on <body>, which would
  // override the view's own font: drop it so the TextEdit's font applies.
  QString html = doc.toHtml();
  static const QRegularExpression bodyStyle(
      QStringLiteral("<body style=\"[^\"]*\">"));
  html.replace(bodyStyle, QStringLiteral("<body>"));
  return html;
}

bool Helpers::openExternalLink(const QString &link) const {
  const QUrl url(link);
  const QString scheme = url.scheme().toLower();
  // Only web pages: a link written by a model or found in OpenAlex could
  // point to a local file or a share (file:, smb:...), opened by a click.
  if ((scheme != u"https" && scheme != u"http") || url.host().isEmpty()) {
    qWarning() << "[Helpers] Link not opened (not a web page):" << link;
    return false;
  }
  return QDesktopServices::openUrl(url);
}

QString Helpers::exportPdf(const QStringList &jsonList, const QString &destPath,
                           const QStringList &paperHashes,
                           bool zoteroPriority) const {
  const auto zotero = zoteroMetaFor(m_database, zoteroPriority);
  QList<PaperSummary> papers;
  for (qsizetype i = 0; i < jsonList.size(); ++i) {
    if (jsonList[i].isEmpty())
      continue;
    PaperSummary summary = SummaryFormat::parseJson(jsonList[i]);
    if (const auto it = zotero.constFind(paperHashes.value(i));
        it != zotero.constEnd())
      MetadataResolver::applyZotero(summary, *it);
    papers.append(summary);
  }
  if (papers.isEmpty())
    return QString();
  return PdfExport::writeHtml(SummaryFormat::reportToHtml(papers), destPath);
}

QString Helpers::exportConversationPdf(const QString &title,
                                       const QString &subtitle,
                                       const QVariantList &messages,
                                       const QString &destPath) const {
  QList<ConversationFormat::Turn> turns;
  for (const QVariant &v : messages) {
    const QVariantMap m = v.toMap();
    const QString role = m.value("role").toString();
    const QString text = m.value("text").toString();
    if (role == QLatin1String("error") || text.trimmed().isEmpty())
      continue;
    turns.append({role == QLatin1String("user"), text});
  }
  if (turns.isEmpty())
    return QString();
  return PdfExport::writeHtml(
      ConversationFormat::toHtml(title, subtitle, turns), destPath);
}

QStringList Helpers::getImagesForHash(const QString &paperHash,
                                      const QString &imgPath) const {
  QDir imgDir(imgPath);
  if (!imgDir.exists())
    return {};
  imgDir.setNameFilters({paperHash + "_page_*.png"});
  QStringList paths;
  for (const QFileInfo &fi : imgDir.entryInfoList())
    paths.append(fi.absoluteFilePath());
  paths.sort();
  return paths;
}

QString Helpers::localFileUrl(const QString &path) const {
  return QUrl::fromLocalFile(path).toString();
}

/* ── Local models ────────────────────────────────────────────── */

// Summarizers sub-folders holding a model .gguf (an mmproj alone is not a
// usable model).
static QStringList scanLocalModels(const QString &summarizersPath) {
  QDir d(summarizersPath);
  QStringList models;
  for (const QString &subdir : d.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
    // A copy in progress (.partial-*) or a model being replaced (.old-*):
    // not hidden on Windows, where a leading dot means nothing.
    if (subdir.startsWith(u'.'))
      continue;
    const QStringList ggufs =
        QDir(d.filePath(subdir))
            .entryList(QStringList{"*.gguf"}, QDir::Files | QDir::NoSymLinks);
    for (const QString &f : ggufs) {
      if (!f.contains("mmproj", Qt::CaseInsensitive)) {
        models.append(subdir);
        break;
      }
    }
  }
  return models;
}

void Helpers::refreshLocalModelList() {
  if (!m_config)
    return;
  const QStringList list = scanLocalModels(m_config->summarizersPath());
  if (list != m_localModelList) {
    m_localModelList = list;
    emit localModelListChanged();
  }
}

void Helpers::reloadLocalModels() {
  refreshLocalModelList();
  // Not for a remote backend or an agent: it would be queried (or started)
  // for a list that did not change.
  if (m_config && m_config->activeBackendIsLocal())
    loadActiveBackendModels();
}

bool Helpers::needsLocalModel() {
  if (!m_config)
    return false;
  refreshLocalModelList();
  return m_localModelList.isEmpty() && m_config->activeBackendIsLocal() &&
         !m_config->modelPromptDismissed();
}

QStringList Helpers::localModelList() const { return m_localModelList; }

QString Helpers::deleteLocalModels(const QStringList &folderNames) {
  if (!m_config)
    return tr("No configuration available");
  QStringList failed;
  for (const QString &name : folderNames) {
    if (name.trimmed().isEmpty())
      continue;
    if (!AppPaths::isSafeName(name.trimmed())) {
      qWarning() << "[Helpers] Invalid model name, not deleted:" << name;
      failed << name.trimmed();
      continue;
    }
    const QString folder = m_config->summarizersPath() + "/" + name.trimmed();
    if (QDir(folder).removeRecursively()) {
      qDebug() << "[Helpers] Local model removed:" << folder;
    } else {
      qWarning() << "[Helpers] Could not fully remove" << folder;
      failed << name.trimmed();
    }
  }
  refreshLocalModelList(); // the active backend may be remote
  loadActiveBackendModels();
  if (!failed.isEmpty())
    return tr("These models could not be fully deleted (a file may still be "
              "in use, e.g. by a running summary or query):") +
           "\n\n• " + failed.join("\n• ");
  return {};
}

// A path from QML may be a file: URL (FileDialog::selectedFile) or a native
// path; QUrl::fromUserInput maps both to the local path on every platform.
static QString normalizeLocalPath(const QString &in) {
  if (in.isEmpty())
    return {};
  if (in.startsWith(QLatin1String("file:"), Qt::CaseInsensitive))
    return QUrl(in).toLocalFile();
  return QUrl::fromUserInput(in).toLocalFile();
}

// Copy @p srcPath into @p destDir. Runs on a worker thread: progress is
// queued to the GUI thread, once per percent. Progress is reported over the
// whole operation: @p doneBefore bytes were already copied out of
// @p grandTotal (model + mmproj share one bar). Returns an error message, or
// an empty string on success.
static QString copyFileToDir(const QString &srcPath, const QString &destDir,
                             Helpers *helper, qint64 doneBefore,
                             qint64 grandTotal) {
  const QString fileName = QFileInfo(srcPath).fileName();
  QFile src(srcPath);
  if (!src.open(QIODevice::ReadOnly))
    return Helpers::tr("Cannot read %1: %2").arg(srcPath, src.errorString());
  const qint64 total = src.size();
  if (total <= 0)
    return Helpers::tr("%1 is empty").arg(fileName);

  const QString destPath = destDir + "/" + fileName;
  QFile dest(destPath);
  if (!dest.open(QIODevice::WriteOnly | QIODevice::Truncate))
    return Helpers::tr("Cannot write %1: %2").arg(destPath, dest.errorString());

  // Heap-allocated buffer: this runs on a QThreadPool worker whose default
  // stack is only 1 MB on Windows; a 1 MB stack array overflowed it.
  QByteArray buf(1024 * 1024, Qt::Uninitialized);
  qint64 copied = 0;
  int lastPct = -1;
  while (copied < total) {
    if (helper->isClosing())
      return Helpers::tr("The copy was interrupted: HodeIA is closing");
    const qint64 n = src.read(buf.data(), buf.size());
    if (n <= 0)
      return Helpers::tr("Cannot read %1: %2").arg(srcPath, src.errorString());
    if (dest.write(buf.constData(), n) != n)
      return Helpers::tr("Cannot write %1: %2")
          .arg(destPath, dest.errorString());
    copied += n;
    const qint64 denom = grandTotal > 0 ? grandTotal : total;
    const int pct = static_cast<int>((doneBefore + copied) * 100 / denom);
    if (pct != lastPct) {
      lastPct = pct;
      QMetaObject::invokeMethod(
          helper,
          [helper, fileName, pct] {
            Q_EMIT helper->modelCopyProgress(pct, fileName);
          },
          Qt::QueuedConnection);
    }
  }
  if (!dest.flush())
    return Helpers::tr("Cannot write %1: %2").arg(destPath, dest.errorString());
  return QString();
}

// Put the complete @p staging folder in place of @p folder.  An installed model
// is first moved aside to @p old and put back if the swap fails (a file in use
// on Windows), so @p folder always holds a whole model.  Returns an error
// message, or an empty string on success.
static QString replaceFolder(const QString &staging, const QString &folder,
                             const QString &old) {
  QDir dir;
  const bool hadModel = QFileInfo::exists(folder);
  if (hadModel) {
    QDir(old).removeRecursively();
    if (!dir.rename(folder, old))
      return Helpers::tr("Cannot replace %1: a file may be in use (by a "
                         "running summary or query)")
          .arg(folder);
  }
  if (!dir.rename(staging, folder)) {
    if (hadModel)
      dir.rename(old, folder);
    return Helpers::tr("Cannot move the copied model to %1").arg(folder);
  }
  if (hadModel && !QDir(old).removeRecursively())
    qWarning() << "[Helpers] Could not remove the replaced model" << old;
  return QString();
}

void Helpers::addLocalSummarizer(const QString &modelPath,
                                 const QString &mmprojPath) {
  if (!m_config)
    return;

  const QString modelSrc = normalizeLocalPath(modelPath);
  const QString mmprojSrc = normalizeLocalPath(mmprojPath);
  if (!QFile::exists(modelSrc)) {
    emit modelCopyFinished(false, QString(),
                           tr("Model file does not exist: %1").arg(modelSrc));
    return;
  }
  if (!mmprojSrc.isEmpty() && !QFile::exists(mmprojSrc)) {
    emit modelCopyFinished(false, QString(),
                           tr("MMProj file does not exist: %1").arg(mmprojSrc));
    return;
  }

  const QString name = QFileInfo(modelSrc).completeBaseName();
  if (!AppPaths::isSafeName(name)) {
    emit modelCopyFinished(false, QString(),
                           tr("Invalid model file name: %1").arg(name));
    return;
  }
  const QString root = m_config->summarizersPath();
  const QString folder = root + "/" + name;
  // The file picked may be the installed one (the dialog can open in
  // Models/Summarizers): nothing to copy.
  if (QFileInfo(modelSrc).canonicalPath() == QFileInfo(folder).canonicalFilePath()) {
    emit modelCopyFinished(false, QString(),
                           tr("This model is already installed: %1").arg(name));
    return;
  }

  // Copied into a staging folder, which replaces the installed model only once
  // complete: a failed copy (disk full) never loses the model already there,
  // and a file being read is never truncated by its own copy.
  const QString staging = root + "/.partial-" + name;
  QDir(staging).removeRecursively(); // left over by an interrupted copy
  if (!QDir().mkpath(staging)) {
    emit modelCopyFinished(false, QString(),
                           tr("Cannot create folder %1").arg(staging));
    return;
  }

  // One task, files copied one after the other (both go to the same disk:
  // copying them in parallel gains nothing).
  m_pool.start([this, modelSrc, mmprojSrc, root, name,
                                        folder, staging] {
    const qint64 modelSize = QFileInfo(modelSrc).size();
    const qint64 grandTotal =
        modelSize + (mmprojSrc.isEmpty() ? 0 : QFileInfo(mmprojSrc).size());
    QString error = copyFileToDir(modelSrc, staging, this, 0, grandTotal);
    if (error.isEmpty() && !mmprojSrc.isEmpty())
      error = copyFileToDir(mmprojSrc, staging, this, modelSize, grandTotal);
    if (error.isEmpty())
      error = replaceFolder(staging, folder, root + "/.old-" + name);
    if (!error.isEmpty())
      QDir(staging).removeRecursively(); // only the copy: never the model

    QMetaObject::invokeMethod(
        this,
        [this, folder, error] {
          const bool ok = error.isEmpty();
          emit modelCopyFinished(ok, ok ? folder : QString(), error);
          if (ok)
            loadActiveBackendModels(); // also rescans the local models
        },
        Qt::QueuedConnection);
  });
}

/* ── Backends ────────────────────────────────────────────────── */

void Helpers::checkRemoteModels(const QString &name, const QString &apiUrl,
                                const QString &apiKey, const QString &api) {
  ++m_modelsRequest;
  if (apiUrl.isEmpty()) {
    emit modelsChecked(false, {}, tr("URL is empty"));
    return;
  }
  fetchRemoteModels(apiUrl, apiKey, api, name);
}

void Helpers::loadActiveBackendModels() {
  if (!m_config)
    return;
  ++m_modelsRequest;
  const QVariantMap cfg = m_config->backendConfig(m_config->activeBackend());
  if (cfg.value("api").toString() == QLatin1String("agent")) {
    cancelPendingReply();
    // Saved by a version that dropped the agent: find it again, and save it.
    if (cfg.value("agent").toString().isEmpty()) {
      const QString agent = AgentBackend::guessAgent(cfg.value("name").toString());
      if (!agent.isEmpty()) {
        qInfo() << "[Helpers] backend" << cfg.value("name").toString() << "repaired: agent"
                << agent;
        m_config->setAgentBackend(cfg.value("name").toString(), agent,
                                  cfg.value("url").toString());
        loadActiveBackendModels();
        return;
      }
    }
    // The last list at once (an agent may take seconds to start), then the
    // agent's current one.
    const QStringList known = cfg.value("models").toStringList();
    if (!known.isEmpty())
      emit modelsChecked(true, known, QString());
    fetchAgentModels(cfg, QString());
    return;
  }
  const QString url = cfg.value("url").toString();
  if (!url.isEmpty()) {
    fetchRemoteModels(url, cfg.value("api_key").toString(),
                      cfg.value("api").toString(), QString());
    return;
  }
  // Local backend: a pending remote request must not overwrite the list.
  cancelPendingReply();
  refreshLocalModelList();
  // Success even when empty: the scan worked, there is just no model left
  // (the combobox must then be cleared, not left showing a deleted model).
  emit modelsChecked(true, m_localModelList, QString());
}

QVariantList Helpers::agentProfiles() const { return AgentBackend::profiles(); }

void Helpers::checkAgentModels(const QString &name, const QString &agentId,
                               const QString &command) {
  ++m_modelsRequest;
  cancelPendingReply();
  fetchAgentModels({{"api", "agent"}, {"agent", agentId}, {"url", command.trimmed()}},
                   name);
}

void Helpers::fetchAgentModels(const QVariantMap &config, const QString &saveAs) {
  const int request = m_modelsRequest;
  m_pool.start([this, config, saveAs, request] {
    const auto models = AgentBackend::listModels(config);
    QMetaObject::invokeMethod(
        this,
        [this, models, config, saveAs, request] {
          if (request != m_modelsRequest)
            return; // another listing was asked meanwhile
          const QString name = saveAs.isEmpty() && m_config ? m_config->activeBackend() : saveAs;
          if (!models) {
            qWarning() << "[Helpers] agent models not listed:" << models.error();
            if (saveAs.isEmpty() && m_config) {
              // At startup: keep the backend usable with the last list, or
              // at least the saved model, and say why it is not refreshed.
              QStringList fallback = config.value("models").toStringList();
              if (fallback.isEmpty() && !m_config->activeModel().isEmpty())
                fallback.append(m_config->activeModel());
              if (!fallback.isEmpty())
                emit modelsChecked(true, fallback, QString());
              Notifier::post(QStringLiteral("agent-models"), tr("Agent Not Available"),
                             tr("The models of %1 could not be listed:\n%2").arg(name, models.error()));
              return;
            }
            emit modelsChecked(false, {}, models.error());
            return;
          }
          if (!saveAs.isEmpty() && m_config) {
            m_config->setAgentBackend(saveAs, config.value("agent").toString(),
                                      config.value("url").toString());
            m_config->setActiveBackend(saveAs);
          }
          if (m_config)
            m_config->setBackendModels(name, *models);
          if (*models != config.value("models").toStringList() || !saveAs.isEmpty())
            emit modelsChecked(true, *models, QString());
        },
        Qt::QueuedConnection);
  });
}

// Drop a pending /models request silently: disconnected first, its abort()
// must not report a spurious "Operation canceled" failure.
void Helpers::cancelPendingReply() {
  if (!m_currentReply)
    return;
  m_currentReply->disconnect(this);
  m_currentReply->abort();
  m_currentReply->deleteLater();
  m_currentReply = nullptr;
}

void Helpers::fetchRemoteModels(const QString &apiUrl, const QString &apiKey,
                                const QString &api, const QString &saveAs) {
  cancelPendingReply();

  QNetworkRequest req;
  if (api == QLatin1String("anthropic")) {
    // GET /v1/models: same {"data":[{"id":...}]} shape as OpenAI's list.
    req.setUrl(AnthropicApi::endpointUrl(apiUrl, QStringLiteral("models")));
    req.setRawHeader("x-api-key", apiKey.toUtf8());
    req.setRawHeader("anthropic-version", AnthropicApi::kApiVersion);
  } else {
    req.setUrl(RemoteBackend::endpointUrl(apiUrl, QStringLiteral("models")));
    if (!apiKey.isEmpty())
      req.setRawHeader("Authorization", ("Bearer " + apiKey).toUtf8());
  }

  QNetworkReply *reply = m_networkManager->get(req);
  m_currentReply = reply;
  QObject::connect(reply, &QNetworkReply::finished, this,
                   [this, reply, apiUrl, apiKey, api, saveAs] {
                     if (m_currentReply == reply)
                       m_currentReply = nullptr;
                     reply->deleteLater();
                     if (handleModelsReply(reply) && !saveAs.isEmpty() &&
                         m_config) {
                       m_config->setBackend(saveAs, apiUrl, apiKey,
                                            api.isEmpty() ? QStringLiteral("openai")
                                                          : api);
                       m_config->setActiveBackend(saveAs);
                     }
                   });
}

bool Helpers::handleModelsReply(QNetworkReply *reply) {
  if (reply->error() != QNetworkReply::NoError) {
    emit modelsChecked(false, {}, reply->errorString());
    return false;
  }
  const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
  if (!doc.isObject()) {
    emit modelsChecked(false, {}, tr("Invalid JSON"));
    return false;
  }
  QStringList models;
  for (const auto &e : doc.object().value("data").toArray()) {
    const QString id = e.toObject().value("id").toString();
    if (!id.isEmpty())
      models.append(id);
  }
  qDebug() << "[Helpers] Received" << models.size() << "model(s) from server";
  emit modelsChecked(true, models, QString());
  return true;
}
