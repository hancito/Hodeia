#include "configmanager.h"
#include "apppaths.h"
#include "notifier.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>
#include <functional>

ConfigManager::ConfigManager(QObject *parent) : QObject(parent) {
  loadConfig(); // Automatically load the file when instantiated

  // If no backends were loaded, seed the default llama.cpp backend
  if (m_backendList.isEmpty()) {
    QVariantMap defaultBackend;
    defaultBackend["name"] = QStringLiteral("Llama.cpp");
    defaultBackend["url"] = QStringLiteral("");
    defaultBackend["api_key"] = QStringLiteral("");
    m_backendList.append(defaultBackend);
    m_activeBackend = QStringLiteral("Llama.cpp");
    saveConfig();
  }

  // Create "Default" project if no projects exist yet
  QDir projRoot(projectsRoot());
  if (!projRoot.exists() ||
      projRoot.entryList(QDir::Dirs | QDir::NoDotAndDotDot).isEmpty()) {
    (void)createProject("Default");
  }
  ensureModelsDirectory();
  seedBundledModels();
  selectDefaultModel();
  refreshProjectList();

  // The remembered project may be gone (deleted by hand, or settings reset):
  // open an existing one rather than starting without a database.
  if (!m_projectList.isEmpty() && !m_projectList.contains(m_lastProject))
    setLastProject(m_projectList.contains("Default") ? QStringLiteral("Default")
                                                     : m_projectList.first());
}

ConfigManager::~ConfigManager() { saveConfig(); }

QString ConfigManager::getFilePath() const {
  // Finds location like: AppData/Roaming/Hodeia/ or ~/.local/share/Hodeia/
  QDir().mkpath(AppPaths::dataDir()); // Creates directory if it doesn't exist yet
  return AppPaths::configFile();
}

void ConfigManager::loadConfig() {
  QFile file(getFilePath());
  if (!file.open(QIODevice::ReadOnly))
    return; // Use hardcoded defaults if file missing
  // A file written before 0.99rc4 was readable by every account (S4).
  file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);

  QJsonParseError parseError;
  QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
  if (!doc.isObject()) {
    // Keep a copy of the damaged file, then start from defaults: saving them
    // over the original would silently erase the user's backends and key.
    file.close();
    const QString backup = getFilePath() + ".damaged";
    QFile::remove(backup);
    const bool kept = QFile::copy(getFilePath(), backup);
    if (!kept)
      m_configUnreadable = true; // no copy: don't overwrite the original
    qWarning() << "[Config] Settings file unreadable:"
               << parseError.errorString() << "| backup:" << kept;
    Notifier::post(
        "config-load", tr("Settings Reset"),
        kept ? tr("The settings file was damaged and could not be read, so "
                  "default settings are used. Backends and the OpenAlex API "
                  "key may need to be entered again.\n\nA copy of the damaged "
                  "file was kept:\n%1")
                   .arg(QDir::toNativeSeparators(backup))
             : tr("The settings file was damaged and could not be read, so "
                  "default settings are used for this session. Changes will "
                  "not be saved, to keep the original file:\n%1")
                   .arg(QDir::toNativeSeparators(getFilePath())));
    return;
  }
  {
    QJsonObject obj = doc.object();
    m_activeThemeIndex = obj.value("activeThemeIndex").toInt(0);
    m_lastProject = obj.value("lastProject").toString("");
    m_activeBackend = obj.value("activeBackend").toString("");
    m_activeModel = obj.value("activeModel").toString("");
    m_openAlexApiKey = obj.value("openAlexApiKey").toString("");
    m_language = obj.value("language").toString("en");
    m_outputLanguage = obj.value("outputLanguage").toString(Prompts::kDefaultLanguage);
    if (!Prompts::outputLanguages().contains(m_outputLanguage))
      m_outputLanguage = Prompts::kDefaultLanguage;
    m_queryContextTokens = qMax(0, obj.value("queryContextTokens").toInt(0));
    m_zoteroDataDir = obj.value("zoteroDataDir").toString();
    m_zoteroPriority = obj.value("zoteroPriority").toBool(false);
    m_agentMode = obj.value("agentMode").toBool(false);
    m_checkUpdatesAtStartup = obj.value("checkUpdatesAtStartup").toBool(true);
    m_skippedUpdateVersion = obj.value("skippedUpdateVersion").toString();
    m_modelPromptDismissed = obj.value("modelPromptDismissed").toBool(false);
    // Support string "visualMode", old int "visualMode", and legacy
    // "useVisualContext" bool.
    if (obj.contains("visualMode")) {
      QJsonValue v = obj.value("visualMode");
      if (v.isString()) {
        // Map legacy English string keys to the enum
        const QString s = v.toString();
        if (s == "Text only")
          m_visualModeIndex = 0;
        else if (s == "Full (all pages)")
          m_visualModeIndex = 2;
        else
          m_visualModeIndex = 1;
      } else {
        m_visualModeIndex = v.toInt(0);
      }
    } else if (obj.contains("useVisualContext")) {
      m_visualModeIndex = obj.value("useVisualContext").toBool(true) ? 1 : 0;
    }

    // Load backend list from JSON array
    // Expected format: [{"name":"..", "url":"..", "api_key":".."}, ...]
    QJsonArray backendArray = obj.value("backendList").toArray();
    m_backendList.clear();
    for (const auto &item : backendArray) {
      if (item.isObject()) {
        m_backendList.append(item.toObject().toVariantMap());
      }
    }
  }
}

void ConfigManager::saveConfig() {
  // Never overwrite a settings file we could not read: the user's backends
  // and API key would be lost (see loadConfig()).
  if (m_configUnreadable)
    return;

  // Write to a temporary file then swap it in, so a full disk or a crash
  // cannot leave a truncated settings file behind.
  QSaveFile file(getFilePath());
  if (!file.open(QIODevice::WriteOnly)) {
    reportSaveFailure(file.errorString());
    return;
  }

  QJsonObject obj;
  obj["activeThemeIndex"] = m_activeThemeIndex;
  obj["lastProject"] = m_lastProject;
  obj["activeBackend"] = m_activeBackend;
  obj["activeModel"] = m_activeModel;
  obj["openAlexApiKey"] = m_openAlexApiKey;
  obj["visualMode"] = m_visualModeIndex;
  obj["language"] = m_language;
  obj["outputLanguage"] = m_outputLanguage;
  obj["queryContextTokens"] = m_queryContextTokens;
  obj["zoteroDataDir"] = m_zoteroDataDir;
  obj["zoteroPriority"] = m_zoteroPriority;
  obj["agentMode"] = m_agentMode;
  obj["checkUpdatesAtStartup"] = m_checkUpdatesAtStartup;
  obj["skippedUpdateVersion"] = m_skippedUpdateVersion;
  obj["modelPromptDismissed"] = m_modelPromptDismissed;

  // Save backend list as JSON array of objects, every key kept: besides
  // name, url and api_key, "api" ("openai", "anthropic", "agent"), and for
  // an agent backend "agent" (its profile) and "models" (last listed).
  QJsonArray backendArray;
  for (const auto &entry : m_backendList) {
    const QVariantMap map = entry.toMap();
    QJsonObject backendObj = QJsonObject::fromVariantMap(map);
    backendObj["name"] = map.value("name").toString();
    backendObj["url"] = map.value("url").toString();
    backendObj["api_key"] = map.value("api_key").toString();
    backendArray.append(backendObj);
  }
  obj["backendList"] = backendArray;

  QJsonDocument doc(obj);
  file.write(doc.toJson());
  // API keys inside: the user's only (Linux, macOS; S4).
  file.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
  if (!file.commit())
    reportSaveFailure(file.errorString());
}

void ConfigManager::reportSaveFailure(const QString &error) const {
  qWarning() << "[Config] Cannot save settings to" << getFilePath() << ":"
             << error;
  Notifier::post(
      "config-save", tr("Settings Not Saved"),
      tr("Your settings could not be saved, so changes (backends, API key, "
         "theme, active project...) will be lost when HodeIA closes.\n\n"
         "%1\n%2\n\nCheck the free disk space and the permissions of this "
         "folder.")
          .arg(QDir::toNativeSeparators(getFilePath()), error));
}

// Setters save automatically to disk whenever a value changes
void ConfigManager::setActiveThemeIndex(int index) {
  if (m_activeThemeIndex != index) {
    m_activeThemeIndex = index;
    emit activeThemeIndexChanged();
    saveConfig();
  }
}

void ConfigManager::setLastProject(const QString &path) {
  if (m_lastProject != path) {
    m_lastProject = path;
    emit lastProjectChanged();
    saveConfig();
  }
}

void ConfigManager::setActiveBackend(const QString &backend) {
  if (m_activeBackend != backend) {
    m_activeBackend = backend;
    emit activeBackendChanged();
    saveConfig();
  }
}

void ConfigManager::setActiveModel(const QString &model) {
  if (m_activeModel != model) {
    m_activeModel = model;
    emit activeModelChanged();
    saveConfig();
  }
}

void ConfigManager::setZoteroDataDir(const QString &dir) {
  if (m_zoteroDataDir != dir) {
    m_zoteroDataDir = dir;
    emit zoteroDataDirChanged();
    saveConfig();
  }
}

void ConfigManager::setZoteroPriority(bool priority) {
  if (m_zoteroPriority != priority) {
    m_zoteroPriority = priority;
    emit zoteroPriorityChanged();
    saveConfig();
  }
}

void ConfigManager::setAgentMode(bool agentMode) {
  if (m_agentMode != agentMode) {
    m_agentMode = agentMode;
    emit agentModeChanged();
    saveConfig();
  }
}

void ConfigManager::setCheckUpdatesAtStartup(bool check) {
  if (m_checkUpdatesAtStartup != check) {
    m_checkUpdatesAtStartup = check;
    emit checkUpdatesAtStartupChanged();
    saveConfig();
  }
}

void ConfigManager::setSkippedUpdateVersion(const QString &version) {
  if (m_skippedUpdateVersion != version) {
    m_skippedUpdateVersion = version;
    emit skippedUpdateVersionChanged();
    saveConfig();
  }
}

void ConfigManager::setModelPromptDismissed(bool dismissed) {
  if (m_modelPromptDismissed != dismissed) {
    m_modelPromptDismissed = dismissed;
    emit modelPromptDismissedChanged();
    saveConfig();
  }
}

void ConfigManager::setOpenAlexApiKey(const QString &key) {
  if (m_openAlexApiKey != key) {
    m_openAlexApiKey = key;
    // A new key deserves a new warning if it is refused too.
    Notifier::forget("openalex-auth");
    Notifier::forget("openalex-limit");
    emit openAlexApiKeyChanged();
    saveConfig();
  }
}

QStringList ConfigManager::visualModeList() const {
  return {tr("Text only"), tr("Reduced (figures/tables)"),
          tr("Full (all pages)")};
}

void ConfigManager::setVisualMode(int mode) {
  if (mode < 0 || mode > 2)
    return;
  if (m_visualModeIndex != mode) {
    m_visualModeIndex = mode;
    emit visualModeChanged();
    saveConfig();
  }
}

QString ConfigManager::language() const { return m_language; }

QVariantList ConfigManager::outputLanguages() const {
  QVariantList list;
  for (const QString &code : Prompts::outputLanguages())
    list.append(QVariantMap{{"code", code}, {"name", Prompts::nativeName(code)}});
  return list;
}

void ConfigManager::setOutputLanguage(const QString &language) {
  if (!Prompts::outputLanguages().contains(language) ||
      m_outputLanguage == language)
    return;
  m_outputLanguage = language;
  emit outputLanguageChanged();
  saveConfig();
}

void ConfigManager::setQueryContextTokens(int tokens) {
  tokens = qMax(0, tokens);
  if (m_queryContextTokens != tokens) {
    m_queryContextTokens = tokens;
    emit queryContextTokensChanged();
    saveConfig();
  }
}

void ConfigManager::setLanguage(const QString &lang) {
  if (m_language != lang) {
    m_language = lang;
    emit languageChanged();
    saveConfig();
  }
}

VisualMode ConfigManager::visualModeEnum() const {
  switch (m_visualModeIndex) {
  case 0:
    return VisualMode::TextOnly;
  case 2:
    return VisualMode::Full;
  default:
    return VisualMode::Reduced;
  }
}

bool ConfigManager::useVisualContext() const {
  return visualModeEnum() != VisualMode::TextOnly;
}

void ConfigManager::setBackendList(const QVariantList &backends) {
  if (m_backendList != backends) {
    m_backendList = backends;
    emit backendListChanged();
    saveConfig();
  }
}

QVariantMap ConfigManager::backendConfig(const QString &name) const {
  for (const auto &entry : m_backendList) {
    QVariantMap map = entry.toMap();
    if (map.value("name").toString() == name) {
      return map;
    }
  }
  return QVariantMap();
}

bool ConfigManager::activeBackendIsLocal() const {
  const QVariantMap backend = backendConfig(m_activeBackend);
  return backend.value("url").toString().isEmpty() &&
         backend.value("api").toString() != QLatin1String("agent");
}

void ConfigManager::setBackend(const QString &name, const QString &url,
                               const QString &apiKey, const QString &api) {
  // Update existing entry
  for (int i = 0; i < m_backendList.size(); ++i) {
    QVariantMap map = m_backendList[i].toMap();
    if (map.value("name").toString() == name) {
      map["url"] = url;
      map["api_key"] = apiKey;
      map["api"] = api;
      m_backendList[i] = map;
      emit backendListChanged();
      saveConfig();
      return;
    }
  }
  // Add new entry
  QVariantMap newBackend;
  newBackend["name"] = name;
  newBackend["url"] = url;
  newBackend["api_key"] = apiKey;
  newBackend["api"] = api;
  m_backendList.append(newBackend);
  emit backendListChanged();
  saveConfig();
}

void ConfigManager::setBackendModels(const QString &name, const QStringList &models) {
  for (int i = 0; i < m_backendList.size(); ++i) {
    QVariantMap map = m_backendList[i].toMap();
    if (map.value("name").toString() != name)
      continue;
    if (map.value("models").toStringList() == models)
      return;
    map["models"] = models;
    m_backendList[i] = map;
    saveConfig(); // no backendListChanged: nothing the lists show changed
    return;
  }
}

void ConfigManager::setAgentBackend(const QString &name, const QString &agentId,
                                    const QString &command) {
  QVariantMap entry{{"name", name}, {"api", "agent"}, {"agent", agentId}, {"url", command}};
  for (int i = 0; i < m_backendList.size(); ++i)
    if (m_backendList[i].toMap().value("name").toString() == name) {
      m_backendList[i] = entry;
      emit backendListChanged();
      saveConfig();
      return;
    }
  m_backendList.append(entry);
  emit backendListChanged();
  saveConfig();
}

void ConfigManager::removeBackend(const QString &name) {
  for (int i = 0; i < m_backendList.size(); ++i) {
    if (m_backendList[i].toMap().value("name").toString() == name) {
      m_backendList.removeAt(i);
      emit backendListChanged();
      saveConfig();
      return;
    }
  }
}

QString ConfigManager::projectsRoot() const {
  QDir().mkpath(AppPaths::dataDir());
  return AppPaths::projectsRoot();
}

std::expected<void, QString>
ConfigManager::createProject(const QString &projectName) {
  if (projectName.trimmed().isEmpty())
    return std::unexpected{tr("Project name is empty")};
  if (!AppPaths::isSafeName(projectName.trimmed()))
    return std::unexpected{
        tr("A project name cannot start with a dot or contain /, \\ or :")};

  QString projectDir = projectsRoot() + "/" + projectName.trimmed();

  // Check if project already exists
  if (QDir(projectDir).exists()) {
    qWarning() << "Project already exists:" << projectDir;
    return std::unexpected{
        tr("Project already exists: %1").arg(projectName.trimmed())};
  }

  QDir rootDir;
  if (!rootDir.mkpath(projectDir + "/IMG")) {
    qWarning() << "Failed to create project folder:" << projectDir;
    return std::unexpected{
        tr("Failed to create the project folder: %1").arg(projectDir)};
  }

  // Create project database file
  QString dbPath = projectDir + "/" + projectName.trimmed() + ".db";
  QFile dbFile(dbPath);
  if (!dbFile.open(QIODevice::WriteOnly)) {
    qWarning() << "Failed to create database file:" << dbPath;
    return std::unexpected{
        tr("Failed to create database file: %1").arg(dbPath)};
  }
  dbFile.close();

  setLastProject(projectName.trimmed());
  saveConfig();
  refreshProjectList();

  emit projectCreated(projectName.trimmed());
  qDebug() << "Project created:" << projectDir << "(DB:" << dbPath << ")";
  return {};
}

std::expected<void, QString>
ConfigManager::switchToProject(const QString &projectName) {
  if (projectName.trimmed().isEmpty())
    return std::unexpected{tr("Project name is empty")};
  if (!AppPaths::isSafeName(projectName.trimmed()))
    return std::unexpected{
        tr("Invalid project name: %1").arg(projectName.trimmed())};

  QString projectDir = projectsRoot() + "/" + projectName.trimmed();
  if (!QDir(projectDir).exists()) {
    qWarning() << "Project does not exist:" << projectDir;
    return std::unexpected{
        tr("Project does not exist: %1").arg(projectName.trimmed())};
  }

  setLastProject(projectName.trimmed());
  return {};
}

std::expected<void, QString>
ConfigManager::deleteProjects(const QStringList &projectNames) {
  if (projectNames.isEmpty())
    return std::unexpected{tr("No project names provided")};

  // Check if active project is among those to delete
  bool activeWillBeDeleted = false;
  for (const QString &name : projectNames) {
    if (name.trimmed() == m_lastProject.trimmed()) {
      activeWillBeDeleted = true;
      break;
    }
  }

  bool anyDeleted = false;
  QStringList failed;

  for (const QString &projectName : projectNames) {
    if (projectName.trimmed().isEmpty())
      continue;
    if (!AppPaths::isSafeName(projectName.trimmed())) {
      qWarning() << "Invalid project name, skipping:" << projectName;
      failed << projectName.trimmed();
      continue;
    }

    QString projectDir = projectsRoot() + "/" + projectName.trimmed();
    QDir dir(projectDir);
    if (!dir.exists()) {
      qWarning() << "Project does not exist, skipping:" << projectDir;
      continue;
    }

    // Remove the folder and everything in it (project .db plus its SQLite
    // -wal/-shm side files, IMG/, ...).  On Windows a file that is still
    // open cannot be deleted, so the caller must close the project database
    // first (see DatabaseManager::deleteProjects).  removeRecursively() keeps
    // going on errors and reports overall failure, so check the result.
    if (!dir.removeRecursively()) {
      qWarning() << "Project could not be fully deleted (file in use?):"
                 << projectDir;
      failed << projectName.trimmed();
      continue;
    }

    anyDeleted = true;
    emit projectDeleted(projectName.trimmed());
    qDebug() << "Project deleted:" << projectDir;
  }

  refreshProjectList();

  // If the active project was deleted, switch to another.  A project whose
  // folder could not be removed is still listed, so it may be picked again.
  if (activeWillBeDeleted && !failed.contains(m_lastProject.trimmed())) {
    if (!m_projectList.isEmpty()) {
      (void)switchToProject(m_projectList.first());
    } else {
      (void)createProject("Default");
    }
  }

  if (!failed.isEmpty())
    return std::unexpected{
        tr("Could not fully delete project(s): %1. A file may still be in "
           "use.")
            .arg(failed.join(", "))};

  if (!anyDeleted)
    return std::unexpected{tr("No projects were deleted (none existed)")};

  return {};
}

std::expected<void, QString> ConfigManager::resetActiveProject() {
  QString name = m_lastProject.trimmed();
  if (name.isEmpty()) {
    qWarning() << "No active project to reset";
    return std::unexpected{tr("No active project to reset")};
  }
  if (!AppPaths::isSafeName(name))
    return std::unexpected{tr("Invalid project name: %1").arg(name)};

  QString projectDir = projectsRoot() + "/" + name;
  QDir dir(projectDir);
  if (!dir.exists()) {
    qWarning() << "Active project directory does not exist:" << projectDir;
    return std::unexpected{
        tr("Active project directory does not exist: %1").arg(projectDir)};
  }

  // Remove all contents but the project's memory (its subject, decisions,
  // the user's preferences: not data of the papers), and its lock file,
  // which an agent may hold right now.
  const QString memory = QFileInfo(AppPaths::projectMemoryPath(name)).fileName();
  const QStringList kept = {memory, memory + ".lock"};
  dir.setFilter(QDir::AllEntries | QDir::NoDotAndDotDot);
  const QFileInfoList entries = dir.entryInfoList();
  QStringList notRemoved;
  for (const QFileInfo &entry : entries) {
    if (entry.isFile() && kept.contains(entry.fileName()))
      continue;
    const bool removed = entry.isDir()
                             ? QDir(entry.absoluteFilePath()).removeRecursively()
                             : QFile::remove(entry.absoluteFilePath());
    if (!removed) {
      qWarning() << "Could not remove" << entry.absoluteFilePath();
      notRemoved << entry.fileName();
    }
  }
  if (!notRemoved.isEmpty())
    return std::unexpected{
        tr("Some files could not be deleted (still in use?): %1")
            .arg(notRemoved.join(", "))};

  // Recreate subdirectories
  if (!dir.mkpath(projectDir + "/IMG")) {
    qWarning() << "Failed to recreate the image folder of" << projectDir;
    return std::unexpected{
        tr("Failed to recreate the image folder: %1").arg(projectDir + "/IMG")};
  }

  // Recreate empty database
  QString dbPath = projectDir + "/" + name + ".db";
  QFile dbFile(dbPath);
  if (!dbFile.open(QIODevice::WriteOnly)) {
    qWarning() << "Failed to recreate database file:" << dbPath;
    return std::unexpected{
        tr("Failed to recreate database file: %1").arg(dbPath)};
  }
  dbFile.close();

  refreshProjectList();
  qDebug() << "Project reset:" << projectDir;
  return {};
}

void ConfigManager::ensureModelsDirectory() {
  QDir modelsDir(modelsRoot());
  if (!modelsDir.exists()) {
    for (const char *sub : {"Embedders", "Summarizers"})
      if (!modelsDir.mkpath(sub))
        qWarning() << "Failed to create the models folder:"
                   << modelsDir.filePath(sub);
  }
}

void ConfigManager::seedBundledModels() {
  // The bundled model tree (Embedders/; the summarizer is downloaded, see
  // ModelDownloader) ships in
  // Resources/Models/ next to the executable in a normal install.  At startup
  // we copy every file that is missing from the data dir into place.  This is
  // idempotent: a fresh install seeds the whole tree, while a version bump only
  // fills in newly-bundled models and never overwrites files the user already
  // has.  A bundled file the user deleted or renamed is copied again.
  const QString srcRoot = AppPaths::bundledModelsRoot();
  if (!QDir(srcRoot).exists()) {
    qWarning() << "[Config] No bundled model tree found at" << srcRoot;
    return;
  }

  const QString destRoot = modelsRoot();

  // Recursively copy files from `src` into `dest`, creating directories as
  // needed and skipping files that already exist at the destination.
  QStringList failed;
  std::function<void(const QString &, const QString &)> copyMissing;
  copyMissing = [&](const QString &src, const QString &dest) {
    QDir srcDir(src);
    if (!srcDir.exists())
      return;
    srcDir.setFilter(QDir::Dirs | QDir::Files | QDir::NoDotAndDotDot);
    for (const QFileInfo &entry : srcDir.entryInfoList()) {
      const QString destEntry = dest + "/" + entry.fileName();
      if (entry.isDir()) {
        copyMissing(entry.absoluteFilePath(), destEntry);
      } else if (!QFile::exists(destEntry)) {
        QDir().mkpath(QFileInfo(destEntry).absolutePath());
        if (QFile::copy(entry.absoluteFilePath(), destEntry)) {
          qInfo() << "[Config] Seeded bundled model:" << destEntry;
        } else {
          qWarning() << "[Config] Failed to copy bundled model from"
                     << entry.absoluteFilePath() << "to" << destEntry;
          QFile::remove(destEntry); // don't keep a truncated model
          failed << entry.fileName();
        }
      }
    }
  };

  copyMissing(srcRoot, destRoot);

  if (!failed.isEmpty())
    Notifier::post(
        "seed-models", tr("Bundled Models Not Installed"),
        tr("Some models shipped with HodeIA could not be copied to:\n%1\n\n"
           "• %2\n\nIndexing or summarizing may not work until they are. "
           "Check the free disk space, then restart HodeIA.")
            .arg(QDir::toNativeSeparators(destRoot), failed.join("\n• ")));
}

void ConfigManager::selectDefaultModel() {
  // If the user has already picked a model, leave it alone.
  if (!m_activeModel.isEmpty())
    return;

  // Pick the first local model that actually has a usable (non-mmproj) GGUF,
  // so a fresh install works out of the box without the user touching Settings.
  QDir dir(summarizersPath());
  if (!dir.exists())
    return;
  const QStringList subdirs = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
  for (const QString &name : subdirs) {
    const QStringList ggufs =
        QDir(dir.absoluteFilePath(name))
            .entryList(QStringList{"*.gguf"}, QDir::Files | QDir::NoSymLinks);
    for (const QString &f : ggufs) {
      if (!f.contains("mmproj", Qt::CaseInsensitive)) {
        setActiveModel(name);
        qDebug() << "[Config] Auto-selected default model:" << name;
        return;
      }
    }
  }
}

QString ConfigManager::modelsRoot() const {
  return AppPaths::modelsRoot();
}

QString ConfigManager::embeddersPath() const {
  return AppPaths::embeddersPath();
}

QString ConfigManager::summarizersPath() const {
  return AppPaths::summarizersPath();
}

void ConfigManager::refreshProjectList() {
  QDir projectsDir(projectsRoot());
  if (!projectsDir.exists()) {
    m_projectList.clear();
    return;
  }
  projectsDir.setFilter(QDir::Dirs | QDir::NoDotAndDotDot);
  m_projectList = projectsDir.entryList();
  emit projectListChanged();
}

QString ConfigManager::projectDbPath(const QString &projectName) const {
  return AppPaths::projectDbPath(projectName);
}

QString ConfigManager::projectImgPath(const QString &projectName) const {
  return AppPaths::projectImgPath(projectName);
}
QString ConfigManager::deleteImages(const QStringList &hashList,
                                    const QString &imgPath) const {
  QDir imgDir(imgPath);
  if (!imgDir.exists()) {
    // Nothing to delete (e.g. papers imported without page images).
    qWarning() << "Image directory does not exist:" << imgPath;
    return {};
  }

  int failed = 0;
  for (const QString &hash : hashList) {
    // Match files like: 4ad90c343ca0d5a05e67f80da33a724b_page_001.png
    imgDir.setNameFilters({hash + "_page_*.png"});
    const QFileInfoList matchingFiles = imgDir.entryInfoList();
    for (const QFileInfo &fileInfo : matchingFiles) {
      if (QFile::remove(fileInfo.absoluteFilePath())) {
        qDebug() << "Deleted image:" << fileInfo.absoluteFilePath();
      } else {
        qWarning() << "Failed to delete image:" << fileInfo.absoluteFilePath();
        ++failed;
      }
    }
    if (matchingFiles.isEmpty()) {
      qDebug() << "No images found for hash:" << hash;
    }
  }
  if (failed > 0)
    return tr("%n page image(s) could not be deleted (still in use?). They "
              "only take disk space.",
              nullptr, failed);
  return {};
}
