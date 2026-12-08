#include "projectmemory.h"

#include <QFile>
#include <QFileInfo>
#include <QLockFile>
#include <QRegularExpression>
#include <QSaveFile>
#include <functional>

namespace {

const QStringList kMemoryHeadings = {QStringLiteral("memory"),
                                     QStringLiteral("mémoire")};
const QStringList kProposalHeadings = {
    QStringLiteral("agent proposals"),
    QStringLiteral("propositions des agents")};

/// The heading's name if @p line is a level-2 heading ("## Memory").
QString h2(const QString &line) {
  static const QRegularExpression re(QStringLiteral("^##\\s+(.+?)\\s*#*\\s*$"));
  const auto m = re.match(line);
  return m.hasMatch() ? m.captured(1).toLower() : QString();
}

QString stripComments(QString text) {
  static const QRegularExpression comment(QStringLiteral("<!--.*?-->"),
                                          QRegularExpression::DotMatchesEverythingOption);
  return text.remove(comment);
}

/// "- [2026-12-08, model] text" → its parts.
ProjectMemory::Proposal parseProposal(const QString &bullet) {
  static const QRegularExpression re(QStringLiteral(
      "^-\\s+\\[(\\d{4}-\\d{2}-\\d{2}),\\s*([^\\]]*)\\]\\s*(.*)$"),
                                     QRegularExpression::DotMatchesEverythingOption);
  ProjectMemory::Proposal p;
  const auto m = re.match(bullet);
  if (m.hasMatch()) {
    p.date = QDate::fromString(m.captured(1), Qt::ISODate);
    p.author = m.captured(2).trimmed();
    p.text = m.captured(3).simplified();
  } else {
    p.text = bullet.mid(bullet.startsWith(QLatin1String("- ")) ? 2 : 0).simplified();
  }
  return p;
}

/// A Memory line saved by an agent, not reviewed yet:
/// "- text <!-- saved: 2026-12-08, model -->".
const QRegularExpression &savedRe() {
  static const QRegularExpression re(QStringLiteral(
      "^-\\s+(.*?)\\s*<!--\\s*saved:\\s*(\\d{4}-\\d{2}-\\d{2}),\\s*([^>]*?)\\s*-->\\s*$"));
  return re;
}

/// A note as an agent may write it: one paragraph (no heading, no section
/// of its own), not empty, not too long.
std::expected<QString, QString> cleanNote(const QString &text) {
  const QString note = text.simplified();
  if (note.isEmpty())
    return std::unexpected(QStringLiteral("the note is empty"));
  if (note.size() > ProjectMemory::kMaxProposal)
    return std::unexpected(QString("the note is longer than %1 characters")
                               .arg(ProjectMemory::kMaxProposal));
  return note;
}

QString cleanAuthor(const QString &author) {
  QString by = author.simplified();
  by.remove(']');
  by.remove(QLatin1String("-->"));
  return by.isEmpty() ? QStringLiteral("agent") : by;
}

/// The text of a Memory bullet ("- text", mark or not), or "" if not one.
QString memoryBulletText(const QString &line) {
  const auto m = savedRe().match(line);
  if (m.hasMatch())
    return m.captured(1).simplified();
  return line.startsWith(QLatin1String("- ")) ? stripComments(line.mid(2)).simplified()
                                              : QString();
}

} // namespace

ProjectMemory::ProjectMemory(QString filePath, QString projectName,
                             QString language)
    : m_path(std::move(filePath)), m_project(std::move(projectName)),
      m_french(language == QLatin1String("fr")) {}

bool ProjectMemory::exists() const { return QFileInfo::exists(m_path); }

ProjectMemory::Parts ProjectMemory::read() const {
  Parts parts;
  QFile file(m_path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
    return parts;
  const QStringList lines = QString::fromUtf8(file.readAll()).split('\n');

  enum class Where { Head, Memory, Proposals, Tail } where = Where::Head;
  QStringList head, memory, tail;
  for (const QString &line : lines) {
    const QString heading = h2(line);
    if (!heading.isEmpty()) {
      if (kMemoryHeadings.contains(heading)) {
        where = Where::Memory;
        continue;
      }
      if (kProposalHeadings.contains(heading)) {
        where = Where::Proposals;
        continue;
      }
      where = Where::Tail;
    }
    switch (where) {
    case Where::Head:
      head << line;
      break;
    case Where::Memory:
      memory << line;
      break;
    case Where::Proposals:
      // A bullet starts a proposal; other non-blank lines continue it.
      if (line.startsWith(QLatin1String("- ")))
        parts.proposals << line;
      else if (!line.trimmed().isEmpty() && !parts.proposals.isEmpty())
        parts.proposals.last() += ' ' + line.trimmed();
      break;
    case Where::Tail:
      tail << line;
      break;
    }
  }
  parts.head = head.join('\n').trimmed();
  parts.memory = memory.join('\n').trimmed();
  parts.tail = tail.join('\n').trimmed();
  return parts;
}

QString ProjectMemory::compose(const Parts &parts) const {
  QString head = parts.head;
  if (head.isEmpty())
    head = m_french
               ? QString("# %1 — mémoire du projet\n\n"
                         "<!-- Notes servies aux agents de HodeIA au début de "
                         "chaque session. Les agents ne font que proposer "
                         "(section « Propositions des agents ») : une note "
                         "sert une fois déplacée dans « Mémoire », depuis "
                         "HodeIA ou à la main. -->")
                     .arg(m_project)
               : QString("# %1 — project memory\n\n"
                         "<!-- Notes served to HodeIA's agents at the start "
                         "of each session. Agents only propose (\"Agent "
                         "proposals\"): a note is served once moved into "
                         "\"Memory\", from HodeIA or by hand. -->")
                     .arg(m_project);
  QString out = head + "\n\n## " + (m_french ? "Mémoire" : "Memory") + "\n\n";
  if (!parts.memory.isEmpty())
    out += parts.memory + "\n\n";
  out += QString("## ") + (m_french ? "Propositions des agents" : "Agent proposals") +
         "\n\n";
  for (const QString &p : parts.proposals)
    out += p + "\n";
  if (!parts.proposals.isEmpty())
    out += "\n";
  if (!parts.tail.isEmpty())
    out += parts.tail + "\n";
  return out;
}

std::expected<void, QString> ProjectMemory::update(
    const std::function<std::expected<void, QString>(Parts &)> &change) {
  // HodeIA and the MCP server may write at the same time.
  QLockFile lock(m_path + ".lock");
  if (!lock.tryLock(3000))
    return std::unexpected(QStringLiteral("the memory file is busy"));
  Parts parts = read();
  if (auto r = change(parts); !r)
    return r;
  QSaveFile file(m_path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
    return std::unexpected(file.errorString());
  file.write(compose(parts).toUtf8());
  if (!file.commit())
    return std::unexpected(file.errorString());
  return {};
}

QString ProjectMemory::memory() const {
  return stripComments(read().memory).trimmed();
}

QList<ProjectMemory::Proposal> ProjectMemory::proposals() const {
  QList<Proposal> list;
  for (const QString &bullet : read().proposals)
    list << parseProposal(bullet);
  return list;
}

QList<ProjectMemory::Proposal> ProjectMemory::savedNotes() const {
  QList<Proposal> list;
  for (const QString &line : read().memory.split('\n')) {
    const auto m = savedRe().match(line);
    if (m.hasMatch())
      list << Proposal{QDate::fromString(m.captured(2), Qt::ISODate),
                       m.captured(3).trimmed(), m.captured(1).simplified()};
  }
  return list;
}

QString ProjectMemory::forPrompt() const {
  const QString text = memory();
  if (text.size() <= kPromptMaxChars)
    return text;
  // Whole lines only, then say what is missing.
  qsizetype cut = text.lastIndexOf('\n', kPromptMaxChars);
  if (cut <= 0)
    cut = kPromptMaxChars;
  return text.left(cut) +
         QString("\n[… the memory goes on: %1 more characters, read them "
                 "with get_memory]")
             .arg(text.size() - cut);
}

namespace {
/// Index of the proposal whose text is @p text, -1 if none.
int findProposal(const QStringList &proposals, const QString &text) {
  const QString wanted = text.simplified();
  for (int i = 0; i < proposals.size(); ++i)
    if (parseProposal(proposals[i]).text == wanted)
      return i;
  return -1;
}

/// Index of the Memory line that is the bullet @p text, -1 if none.
int findMemoryLine(const QString &memory, const QString &text) {
  const QString wanted = text.simplified();
  const QStringList lines = memory.split('\n');
  for (int i = 0; i < lines.size(); ++i)
    if (memoryBulletText(lines[i]) == wanted)
      return i;
  return -1;
}
} // namespace

std::expected<void, QString> ProjectMemory::propose(const QString &text,
                                                    const QString &author) {
  const auto note = cleanNote(text);
  if (!note)
    return std::unexpected(note.error());
  const QString bullet =
      QString("- [%1, %2] %3")
          .arg(QDate::currentDate().toString(Qt::ISODate), cleanAuthor(author), *note);
  return update([&](Parts &parts) -> std::expected<void, QString> {
    if (findProposal(parts.proposals, *note) >= 0 || findMemoryLine(parts.memory, *note) >= 0)
      return {}; // already proposed, or already in Memory
    parts.proposals << bullet;
    return {};
  });
}

std::expected<void, QString> ProjectMemory::save(const QString &text,
                                                 const QString &author) {
  const auto note = cleanNote(text);
  if (!note)
    return std::unexpected(note.error());
  const QString line =
      QString("- %1 <!-- saved: %2, %3 -->")
          .arg(*note, QDate::currentDate().toString(Qt::ISODate), cleanAuthor(author));
  return update([&](Parts &parts) -> std::expected<void, QString> {
    if (const int i = findProposal(parts.proposals, *note); i >= 0)
      parts.proposals.removeAt(i); // proposed before: now saved
    if (findMemoryLine(parts.memory, *note) >= 0)
      return {}; // already there
    parts.memory = (parts.memory.isEmpty() ? QString() : parts.memory + "\n") + line;
    return {};
  });
}

std::expected<void, QString> ProjectMemory::accept(const QString &text,
                                                   const QString &edited) {
  // The user's wording has no length limit: only the agents' has.
  const QString wording = edited.simplified().isEmpty() ? text.simplified()
                                                        : edited.simplified();
  if (wording.isEmpty())
    return std::unexpected(QStringLiteral("the note is empty"));
  return update([&](Parts &parts) -> std::expected<void, QString> {
    const int i = findProposal(parts.proposals, text);
    if (i < 0)
      return std::unexpected(QStringLiteral("this proposal is gone"));
    parts.proposals.removeAt(i);
    if (findMemoryLine(parts.memory, wording) < 0)
      parts.memory = (parts.memory.isEmpty() ? QString() : parts.memory + "\n") +
                     "- " + wording;
    return {};
  });
}

std::expected<void, QString> ProjectMemory::keep(const QString &text) {
  return update([&](Parts &parts) -> std::expected<void, QString> {
    QStringList lines = parts.memory.split('\n');
    const int i = findMemoryLine(parts.memory, text);
    if (i < 0)
      return std::unexpected(QStringLiteral("this note is gone"));
    lines[i] = "- " + memoryBulletText(lines[i]);
    parts.memory = lines.join('\n');
    return {};
  });
}

std::expected<void, QString> ProjectMemory::forget(const QString &text) {
  return update([&](Parts &parts) -> std::expected<void, QString> {
    QStringList lines = parts.memory.split('\n');
    const int i = findMemoryLine(parts.memory, text);
    if (i < 0)
      return std::unexpected(QStringLiteral("this note is gone"));
    lines.removeAt(i);
    parts.memory = lines.join('\n').trimmed();
    return {};
  });
}

std::expected<void, QString> ProjectMemory::reject(const QString &text) {
  return update([&](Parts &parts) -> std::expected<void, QString> {
    const int i = findProposal(parts.proposals, text);
    if (i < 0)
      return std::unexpected(QStringLiteral("this proposal is gone"));
    parts.proposals.removeAt(i);
    return {};
  });
}

std::expected<void, QString> ProjectMemory::setMemory(const QString &text) {
  return update([&](Parts &parts) -> std::expected<void, QString> {
    // A heading would cut the section: keep it as text.
    QStringList lines = text.trimmed().split('\n');
    for (QString &line : lines)
      if (line.startsWith(QLatin1String("## ")))
        line.prepend('\\');
    parts.memory = lines.join('\n');
    return {};
  });
}
