#include "conversationformat.h"

#include <QRegularExpression>
#include <QTextDocument>

namespace {

QString escapeLines(const QString &text) {
  return text.trimmed().toHtmlEscaped().replace('\n', QStringLiteral("<br/>"));
}

/// MuPDF cuts the code lines wider than the page: break them.
QString wrapCode(const QString &pre) {
  // Characters, not entities, are counted ("&lt;" is one).
  static const QRegularExpression re(QStringLiteral(
      "((?:(?:<[^>]*>)*(?:&[a-zA-Z0-9#]+;|[^\\n<&])(?:<[^>]*>)*){80})(?=[^\\n])"));
  QString out = pre;
  return out.replace(re, QStringLiteral("\\1\n"));
}

/// MuPDF loses the part of a table row that is taller than a page: a table
/// with a very long cell becomes paragraphs, one per cell.
QString flattenLongCells(const QString &table) {
  constexpr qsizetype kMaxCell = 500;
  static const QRegularExpression cell(
      QStringLiteral("<t[dh][^>]*>(.*?)</t[dh]>"),
      QRegularExpression::DotMatchesEverythingOption);
  static const QRegularExpression anyTag(QStringLiteral("<[^>]*>"));
  bool tooLong = false;
  auto it = cell.globalMatch(table);
  while (it.hasNext() && !tooLong)
    tooLong = it.next().captured(1).remove(anyTag).size() > kMaxCell;
  if (!tooLong)
    return table;
  static const QRegularExpression tableTags(
      QStringLiteral("</?(?:table|thead|tbody|tfoot|tr|td|th)(?:\\s[^>]*)?>"));
  return QString(table).remove(tableTags);
}

/// Replace every match of @p re in @p html with fn(match).
QString mapMatches(const QString &html, const QRegularExpression &re,
                   QString (*fn)(const QString &)) {
  QString out;
  qsizetype last = 0;
  auto it = re.globalMatch(html);
  while (it.hasNext()) {
    const auto m = it.next();
    out += QStringView(html).mid(last, m.capturedStart() - last);
    out += fn(m.captured(0));
    last = m.capturedEnd();
  }
  return out + QStringView(html).mid(last);
}

} // namespace

namespace ConversationFormat {

QString markdownToHtml(const QString &markdown) {
  QTextDocument doc;
  doc.setMarkdown(markdown);
  const QString full = doc.toHtml();

  static const QRegularExpression bodyRe(
      QStringLiteral("<body[^>]*>(.*)</body>"),
      QRegularExpression::DotMatchesEverythingOption);
  const QString body = bodyRe.match(full).captured(1);

  // Qt writes screen styles (pixel sizes, margins, font families) inline on
  // every element, which would override the PDF style sheet: rebuild each
  // opening tag without its attributes, keeping only the emphasis of spans.
  static const QRegularExpression tagRe(
      QStringLiteral("<(/?)([a-zA-Z][a-zA-Z0-9]*)([^>]*)>"));
  static const QRegularExpression boldRe(
      QStringLiteral("font-weight:\\s*(?:[6-9]00|bold)"));
  static const QRegularExpression spanRe(
      QStringLiteral("(colspan|rowspan|start)=\"(\\d+)\""));
  QString out;
  qsizetype last = 0;
  auto it = tagRe.globalMatch(body);
  while (it.hasNext()) {
    const auto m = it.next();
    out += QStringView(body).mid(last, m.capturedStart() - last);
    last = m.capturedEnd();
    const QString tag = m.captured(2).toLower();
    const QString attrs = m.captured(3);
    // No image (local or remote file), no link: their text is enough.
    if (tag == u"img" || tag == u"a")
      continue;
    if (!m.captured(1).isEmpty()) {
      out += "</" + tag + ">";
      continue;
    }
    if (tag == u"br" || tag == u"hr") {
      out += "<" + tag + "/>";
      continue;
    }
    out += "<" + tag;
    if (tag == u"span") {
      QString style;
      if (boldRe.match(attrs).hasMatch())
        style += QStringLiteral("font-weight:bold;");
      if (attrs.contains(u"font-style:italic"))
        style += QStringLiteral("font-style:italic;");
      if (attrs.contains(u"line-through"))
        style += QStringLiteral("text-decoration:line-through;");
      if (attrs.contains(u"monospace"))
        style += QStringLiteral("font-family:monospace;");
      if (!style.isEmpty())
        out += " style=\"" + style + "\"";
    } else {
      auto a = spanRe.globalMatch(attrs);
      while (a.hasNext())
        out += " " + a.next().captured(0);
    }
    out += ">";
  }
  out += QStringView(body).mid(last);

  // Blank lines of the Qt document: the margins already separate blocks.
  static const QRegularExpression emptyRe(
      QStringLiteral("<p>\\s*(?:<br/>)?\\s*</p>"));
  out.remove(emptyRe);

  static const QRegularExpression preRe(
      QStringLiteral("<pre>.*?</pre>"),
      QRegularExpression::DotMatchesEverythingOption);
  static const QRegularExpression tableRe(
      QStringLiteral("<table[^>]*>.*?</table>"),
      QRegularExpression::DotMatchesEverythingOption);
  out = mapMatches(out, preRe, wrapCode);
  return mapMatches(out, tableRe, flattenLongCells);
}

QString toHtml(const QString &title, const QString &subtitle,
               const QList<Turn> &turns) {
  QString html = "<h2>" + escapeLines(title) + "</h2>";
  if (!subtitle.isEmpty())
    html += "<h5>" + escapeLines(subtitle) + "</h5>";
  // The question of a one-question exchange may already be the title.
  bool first = true;
  for (const Turn &turn : turns) {
    if (turn.isUser) {
      if (!(first && turn.text.trimmed() == title.trimmed()))
        html += "<div class=\"question\">" + escapeLines(turn.text) + "</div>";
    } else {
      html += "<div class=\"answer\">" + markdownToHtml(turn.text) + "</div>";
    }
    first = false;
  }
  return html;
}

} // namespace ConversationFormat
