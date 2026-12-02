// SqliteVecManager::embed() with the bundled E5 model: dimension, L2 norm,
// and a query closest to the passage that answers it.

#include "sqlitevec.h"

#include <QFile>
#include <QtTest>

#include <cmath>

class TestEmbedding : public QObject {
  Q_OBJECT

private slots:
  void passagesAndQuery();
};

namespace {

double dot(const float *a, const float *b, int n) {
  double s = 0;
  for (int i = 0; i < n; ++i)
    s += double(a[i]) * b[i];
  return s;
}

} // namespace

void TestEmbedding::passagesAndQuery() {
  const QString model = QStringLiteral(HODEIA_E5_MODEL);
  if (!QFile::exists(model))
    QSKIP("E5 model not available (Git LFS)");
  SqliteVecManager embeddings(nullptr);
  QVERIFY(embeddings.initialize(model));
  const int dim = embeddings.embeddingDim();
  QCOMPARE(dim, 384);

  const QStringList passages{
      "Absenteeism and peer effects: employees are absent from work more "
      "often when their co-workers are often absent.",
      "Monetary policy: the central bank raised its key interest rate to bring "
      "inflation back to its target.",
      "Le dilemme du prisonnier répété : la coopération apparaît quand le jeu "
      "se répète et que les joueurs peuvent punir la défection."};
  const QVector<float> p = embeddings.embed(passages);
  QCOMPARE(p.size(), passages.size() * dim);
  for (int i = 0; i < passages.size(); ++i) {
    const float *v = p.constData() + i * dim;
    QVERIFY2(std::abs(dot(v, v, dim) - 1.0) < 1e-4, "not L2-normalized");
  }

  const QVector<float> q =
      embeddings.embed({"Why do central banks raise interest rates?"},
                       SqliteVecManager::EmbedMode::Query);
  QCOMPARE(q.size(), dim);
  const double monetary = dot(q.constData(), p.constData() + dim, dim);
  QVERIFY(monetary > dot(q.constData(), p.constData(), dim));
  QVERIFY(monetary > dot(q.constData(), p.constData() + 2 * dim, dim));
}

QTEST_GUILESS_MAIN(TestEmbedding)
#include "tst_embedding.moc"
