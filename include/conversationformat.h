#pragma once

#include <QList>
#include <QString>

/// HTML rendering, for the PDF export, of what the Query window shows: a
/// query and its answer, or a conversation with an agent.
namespace ConversationFormat {

struct Turn {
  bool isUser = false;
  QString text; ///< plain text (user) or Markdown (answer)
};

/// HTML body fragment of an answer.  Only structure and emphasis: sizes,
/// margins and fonts are left to the PDF style sheet.
QString markdownToHtml(const QString &markdown);

/// HTML body fragment of the whole exchange.  @p subtitle (backend, model,
/// date) may be empty.
QString toHtml(const QString &title, const QString &subtitle,
               const QList<Turn> &turns);

} // namespace ConversationFormat
