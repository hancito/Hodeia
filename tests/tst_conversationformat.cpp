// Unit tests for ConversationFormat (queries and conversations as HTML) and
// their export to PDF.

#include "conversationformat.h"
#include "pdfexport.h"

#include <QtTest>

#include <mupdf/fitz.h>

class TestConversationFormat : public QObject {
  Q_OBJECT

private slots:
  void keepsStructureOnly();
  void escapesQuestions();
  void titleNotRepeated();
  void wrapsCode();
  void writesPdf();
};

void TestConversationFormat::keepsStructureOnly() {
  const QString html = ConversationFormat::markdownToHtml(
      "## Head\n\nSome **bold** and *it* [link](https://a.b) "
      "![i](file:///x.png), 1 < 2\n\n- one\n- two\n\n3. three\n\n"
      "| a | b |\n|---|---|\n| 1 | 2 |\n");
  QVERIFY(html.contains("<h2>"));
  QVERIFY(html.contains("font-weight:bold;\">bold"));
  QVERIFY(html.contains("font-style:italic;\">it"));
  QVERIFY(html.contains("link"));
  QVERIFY(html.contains("1 &lt; 2"));
  QCOMPARE(html.count("<li>"), 3);
  QVERIFY(html.contains("<table"));
  for (const char *no : {"margin", "px", "<img", "<a", "font-size", "-qt-"})
    QVERIFY2(!html.contains(QLatin1String(no)), qPrintable(html));
}

void TestConversationFormat::escapesQuestions() {
  const QString html =
      ConversationFormat::toHtml("a < b", {}, {{true, "x <b>\ny"}});
  QVERIFY(html.contains("a &lt; b"));
  QVERIFY(html.contains("x &lt;b&gt;<br/>y"));
}

void TestConversationFormat::titleNotRepeated() {
  const QString html =
      ConversationFormat::toHtml("Why?", {}, {{true, "Why?"}, {false, "So."}});
  QCOMPARE(html.count("Why?"), 1);
  QVERIFY(html.contains("So."));
}

void TestConversationFormat::wrapsCode() {
  const QString html = ConversationFormat::markdownToHtml(
      "```\nshort\n" + QString("<").repeated(200) + "\n```\n");
  for (const QString &line : html.split('\n'))
    QVERIFY(line.count("&lt;") <= 80);
  QCOMPARE(html.count("&lt;"), 200);
}

void TestConversationFormat::writesPdf() {
  // Set HODEIA_PDF_OUT to keep the file and look at it.
  QTemporaryDir dir;
  const QString keep = qEnvironmentVariable("HODEIA_PDF_OUT");
  const QString path = keep.isEmpty() ? dir.filePath("é out.pdf") : keep;
  QString longCell = QStringLiteral("mot ").repeated(1500);
  const QString md =
      "# Title\n\nParagraph **bold** `code` firm, εᵢₙ ≠ x².\n\n## Second\n\n"
      "- one\n  - nested\n- two\n\n1. first\n2. second\n\n> A quote\n\n"
      "```\nint main() {\n    return 0;\n}\n" +
      QStringLiteral("x").repeated(300) +
      "\n```\n\n| c | d |\n|---|---|\n| short | table |\n| 2 | x |\n\nAfter.\n\n"
      "| a | b |\n|---|---|\n| 1 | long cell text |\n| 3 | " +
      longCell + " |\n\n" +
      QStringLiteral("Lorem ipsum dolor sit amet. ").repeated(200) +
      "\n\n---\n\n**Sources**\n\n- Doe, J. (2020). A paper.\n";
  const QString html = ConversationFormat::toHtml(
      "Titre", "Claude Code · 30/11/2026",
      {{true, "Première question ?\nsuite"}, {false, md},
       {true, "Deuxième question"}, {false, "Courte réponse."}});
  QCOMPARE(PdfExport::writeHtml(html, QUrl::fromLocalFile(path).toString()), path);
  QFile f(path);
  QVERIFY(f.open(QIODevice::ReadOnly));
  QVERIFY(f.read(5) == "%PDF-");
  f.close();

  // Nothing was lost in the layout (long cell, paragraphs, long code line).
  fz_context *ctx = fz_new_context(nullptr, nullptr, FZ_STORE_DEFAULT);
  QVERIFY(ctx);
  const QByteArray pathUtf8 = path.toUtf8();
  QString text;
  bool read = false;
  fz_document *pdf = nullptr;
  fz_var(read);
  fz_var(pdf);
  fz_try(ctx) {
    fz_register_document_handlers(ctx);
    pdf = fz_open_document(ctx, pathUtf8.constData());
    const int pages = fz_count_pages(ctx, pdf);
    for (int i = 0; i < pages; ++i) {
      fz_buffer *b = fz_new_buffer_from_page_number(ctx, pdf, i, nullptr);
      text += QString::fromUtf8(fz_string_from_buffer(ctx, b));
      fz_drop_buffer(ctx, b);
    }
    read = true;
  }
  fz_catch(ctx) { fz_report_error(ctx); }
  fz_drop_document(ctx, pdf);
  fz_drop_context(ctx);
  QVERIFY(read);
  QCOMPARE(text.count("mot"), 1500);
  QCOMPARE(text.count("Lorem"), 200);
  QVERIFY(text.count('x') >= 300);
  QVERIFY(text.contains("Deuxième question"));
}

QTEST_MAIN(TestConversationFormat)
#include "tst_conversationformat.moc"
