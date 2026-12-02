// LocalBackend::summarize() with a real chat model: the response, constrained
// by the summary's JSON schema, parses with every field.  Skipped unless
// HODEIA_SUMMARY_MODEL names a GGUF (e.g. the downloaded Qwen).

#include "localbackend.h"
#include "prompts.h"
#include "summaryformat.h"

#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

class TestLocalSummary : public QObject {
  Q_OBJECT

private slots:
  void summaryIsSchemaJson();
};

void TestLocalSummary::summaryIsSchemaJson() {
  const QString model = qEnvironmentVariable("HODEIA_SUMMARY_MODEL");
  if (model.isEmpty() || !QFile::exists(model))
    QSKIP("HODEIA_SUMMARY_MODEL not set");

  PromptPayload payload;
  payload.systemPrompt = Prompts::summarySystem(false, QStringLiteral("en"));
  payload.userMessage = Prompts::summaryUser();
  payload.pageBlocks.push_back(
      {1,
       "Peer Effects in the Workplace: Evidence from Absenteeism. "
       "Andrea Ichino and Giovanni Maggi. The Quarterly Journal of Economics, "
       "2000. We study why absenteeism is higher in the south of Italy than "
       "in the north, using the transfers of 1,200 employees of a large "
       "Italian bank between branches. Employees who move to a branch with "
       "higher absenteeism become absent more often: peer effects explain "
       "part of the regional gap. The analysis relies on the bank's records "
       "from 1993 to 1995; individual preferences cannot be observed.",
       {}});

  LocalBackend backend;
  const auto loaded = backend.loadModel(model, payload);
  QVERIFY2(loaded.has_value(), qPrintable(loaded ? QString() : loaded.error()));
  QElapsedTimer timer;
  timer.start();
  const QString raw = backend.summarize(payload);
  qInfo() << "summary in" << timer.elapsed() << "ms:" << raw;

  // The grammar allows no code fence, chatter or repair: plain JSON.
  QJsonParseError err;
  const QJsonDocument doc = QJsonDocument::fromJson(raw.trimmed().toUtf8(), &err);
  QVERIFY2(err.error == QJsonParseError::NoError, qPrintable(err.errorString()));
  const QJsonObject obj = doc.object();
  for (const char *key :
       {"title", "authors", "journal", "year", "topics", "researchObjective",
        "methodology", "coreFindingsAndSignificance", "criticalLimitations",
        "citableSummary"})
    QVERIFY2(obj.contains(key), key);
  QVERIFY(obj.value("year").isDouble());
  QVERIFY(SummaryFormat::tryParseJson(raw).has_value());
}

QTEST_GUILESS_MAIN(TestLocalSummary)
#include "tst_localsummary.moc"
