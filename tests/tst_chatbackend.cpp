// Unit tests for the backend-independent parts of chatbackend: the prompt
// budget of remote backends and the capabilities each backend reports.
// The local (llama.cpp) backend needs a model and is not covered here.

#include "chatbackend.h"
#include "remotebackend.h"

#include <QImage>
#include <QJsonObject>
#include <QtTest>

class TestChatBackend : public QObject {
  Q_OBJECT

private slots:
  void remoteBudget_data();
  void remoteBudget();
  void remoteCaps_data();
  void remoteCaps();
  void remoteImagePart();
  void remoteEndpointUrl_data();
  void remoteEndpointUrl();
};

void TestChatBackend::remoteBudget_data() {
  QTest::addColumn<int>("kind");
  QTest::newRow("openai") << int(ActiveBackend::Kind::OpenAi);
  QTest::newRow("anthropic") << int(ActiveBackend::Kind::Anthropic);
}

void TestChatBackend::remoteBudget() {
  QFETCH(int, kind);
  ActiveBackend active;
  active.kind = ActiveBackend::Kind(kind);
  // The requested size does not matter remotely: no memory fitting.
  for (int promptTokens : {0, 4096, 1'000'000}) {
    const ContextBudget b = estimateContextBudget(active, promptTokens, 4096);
    QVERIFY(b.remote);
    QCOMPARE(b.autoTokens, ContextBudget::RemoteAutoTokens);
    QCOMPARE(b.maxTokens, ContextBudget::RemoteMaxTokens);
    QCOMPARE(b.placement, ContextBudget::Placement::Unknown);
    QVERIFY(!b.truncated);
  }
}

void TestChatBackend::remoteCaps_data() {
  QTest::addColumn<int>("kind");
  QTest::newRow("openai") << int(ActiveBackend::Kind::OpenAi);
  QTest::newRow("anthropic") << int(ActiveBackend::Kind::Anthropic);
}

void TestChatBackend::remoteCaps() {
  QFETCH(int, kind);
  ActiveBackend active;
  active.kind = ActiveBackend::Kind(kind);
  active.modelName = "some-model";
  active.config = {{"url", "http://localhost:1"}, {"api_key", "k"}};
  const auto backend = makeChatBackend(active);
  QVERIFY(backend);
  QVERIFY(!backend->caps().usesLocalGpu);
  backend->cancel();  // nothing in flight: must be a no-op
  backend->release(); // no-op remotely
}

// A page whose rows are not 4-byte aligned (width * 3 = 15): the PNG sent
// must hold exactly its pixels (it once read past the buffer, shearing it).
void TestChatBackend::remoteImagePart() {
  constexpr int w = 5, h = 3;
  PageImage img;
  img.width = w;
  img.height = h;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      img.data.insert(img.data.end(),
                      {static_cast<unsigned char>(x * 40),
                       static_cast<unsigned char>(y * 80), 7});

  const QJsonObject part = RemoteBackend::imageToPart(img);
  QCOMPARE(part["type"].toString(), QString("image_url"));
  const QString url = part["image_url"].toObject()["url"].toString();
  const QString prefix = "data:image/png;base64,";
  QVERIFY(url.startsWith(prefix));
  const QImage png = QImage::fromData(
      QByteArray::fromBase64(url.mid(prefix.size()).toLatin1()), "PNG");
  QCOMPARE(png.size(), QSize(w, h));
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x)
      QCOMPARE(png.pixelColor(x, y), QColor(x * 40, y * 80, 7));
}

// B19: one URL rule for the chat and the model list.
void TestChatBackend::remoteEndpointUrl_data() {
  QTest::addColumn<QString>("base");
  QTest::addColumn<QString>("chat");
  QTest::addColumn<QString>("models");
  QTest::newRow("bare server") << "http://localhost:11434"
                               << "http://localhost:11434/v1/chat/completions"
                               << "http://localhost:11434/v1/models";
  QTest::newRow("bare server, slash") << "http://localhost:8080/"
                                      << "http://localhost:8080/v1/chat/completions"
                                      << "http://localhost:8080/v1/models";
  QTest::newRow("v1") << "https://api.mistral.ai/v1"
                      << "https://api.mistral.ai/v1/chat/completions"
                      << "https://api.mistral.ai/v1/models";
  QTest::newRow("v1, slash") << "http://host:1234/v1/"
                             << "http://host:1234/v1/chat/completions"
                             << "http://host:1234/v1/models";
  QTest::newRow("gemini") << "https://generativelanguage.googleapis.com/v1beta/openai"
                          << "https://generativelanguage.googleapis.com/v1beta/openai/chat/completions"
                          << "https://generativelanguage.googleapis.com/v1beta/openai/models";
  QTest::newRow("openrouter") << "https://openrouter.ai/api/v1"
                              << "https://openrouter.ai/api/v1/chat/completions"
                              << "https://openrouter.ai/api/v1/models";
}

void TestChatBackend::remoteEndpointUrl() {
  QFETCH(QString, base);
  QFETCH(QString, chat);
  QFETCH(QString, models);
  QCOMPARE(RemoteBackend::endpointUrl(base, "chat/completions").toString(), chat);
  QCOMPARE(RemoteBackend::endpointUrl(base, "models").toString(), models);
}

QTEST_GUILESS_MAIN(TestChatBackend)
#include "tst_chatbackend.moc"
