// Unit tests for UpdateChecker: version ordering and the choice of the
// release to offer in a GitHub /releases answer (no network).

#include "updatechecker.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QtTest>

namespace {

QJsonObject release(const QString &tag, bool prerelease = false,
                    bool draft = false) {
  return QJsonObject{{"tag_name", tag},
                     {"prerelease", prerelease},
                     {"draft", draft},
                     {"html_url", "https://example.org/" + tag},
                     {"body", "notes " + tag}};
}

} // namespace

class TestUpdateChecker : public QObject {
  Q_OBJECT

private slots:
  void compare_data();
  void compare();
  void preRelease();
  void stableBuildIgnoresPreReleases();
  void preReleaseBuildSeesPreReleases();
  void skipsDraftsAndJunk();
  void noneNewer();
  void installerAsset();
};

void TestUpdateChecker::compare_data() {
  QTest::addColumn<QString>("a");
  QTest::addColumn<QString>("b");
  QTest::addColumn<int>("sign");
  QTest::newRow("equal") << "0.99rc1" << "v0.99rc1" << 0;
  QTest::newRow("padded") << "1.0" << "1.0.0" << 0;
  QTest::newRow("rc<final") << "0.99rc1" << "0.99" << -1;
  QTest::newRow("rc1<rc2") << "0.99rc1" << "0.99rc2" << -1;
  QTest::newRow("beta<rc") << "0.99beta3" << "0.99rc1" << -1;
  QTest::newRow("alpha<beta") << "1.0alpha" << "1.0beta" << -1;
  QTest::newRow("final<patch") << "0.99" << "0.99.1" << -1;
  QTest::newRow("numeric") << "0.9" << "0.10" << -1;
  QTest::newRow("major") << "0.99" << "1.0rc1" << -1;
  QTest::newRow("invalid<valid") << "nightly" << "0.1" << -1;
}

void TestUpdateChecker::compare() {
  QFETCH(QString, a);
  QFETCH(QString, b);
  QFETCH(int, sign);
  const int ab = UpdateChecker::compareVersions(a, b);
  const int ba = UpdateChecker::compareVersions(b, a);
  QCOMPARE((ab > 0) - (ab < 0), sign);
  QCOMPARE((ba > 0) - (ba < 0), -sign);
}

void TestUpdateChecker::preRelease() {
  QVERIFY(UpdateChecker::isPreRelease("0.99rc1"));
  QVERIFY(UpdateChecker::isPreRelease("v1.0beta"));
  QVERIFY(!UpdateChecker::isPreRelease("1.0"));
  QVERIFY(!UpdateChecker::isPreRelease("garbage"));
}

void TestUpdateChecker::stableBuildIgnoresPreReleases() {
  const QJsonArray releases{release("v1.1rc1", true), release("v1.0.1"),
                            release("v1.0")};
  const auto r = UpdateChecker::newestRelease(releases, "1.0");
  QCOMPARE(r.version, QString("1.0.1"));
  QCOMPARE(r.url, QString("https://example.org/v1.0.1"));
  QCOMPARE(r.notes, QString("notes v1.0.1"));
}

void TestUpdateChecker::preReleaseBuildSeesPreReleases() {
  const QJsonArray releases{release("v0.99rc2", true), release("v0.99rc1", true)};
  QCOMPARE(UpdateChecker::newestRelease(releases, "0.99rc1").version,
           QString("0.99rc2"));
  // The final release wins over its candidates.
  const QJsonArray withFinal{release("v0.99rc2", true), release("v0.99")};
  QCOMPARE(UpdateChecker::newestRelease(withFinal, "0.99rc1").version,
           QString("0.99"));
}

void TestUpdateChecker::skipsDraftsAndJunk() {
  const QJsonArray releases{release("v2.0", false, true), release("nightly"),
                            release("v1.2")};
  QCOMPARE(UpdateChecker::newestRelease(releases, "1.0").version,
           QString("1.2"));
}

void TestUpdateChecker::noneNewer() {
  const QJsonArray releases{release("v0.99rc1", true), release("v0.98")};
  QVERIFY(UpdateChecker::newestRelease(releases, "0.99rc1").version.isEmpty());
  QVERIFY(UpdateChecker::newestRelease({}, "0.99rc1").version.isEmpty());
}

void TestUpdateChecker::installerAsset() {
  const QString sha(64, u'a');
  const QJsonObject good{
      {"name", "Hodeia-1.2-x64.exe"},
      {"state", "uploaded"},
      {"size", 3000000000.0}, // does not fit an int
      {"digest", "sha256:" + sha},
      {"browser_download_url",
       "https://github.com/hancito/Hodeia/releases/download/v1.2/"
       "Hodeia-1.2-x64.exe"}};
  auto pick = [](const QJsonObject &asset) {
    QJsonObject r = release("v1.2");
    r["assets"] = QJsonArray{asset};
    return UpdateChecker::newestRelease({r}, "1.0");
  };
  const auto found = pick(good);
  QVERIFY(found.installerUrl.endsWith("Hodeia-1.2-x64.exe"));
  QCOMPARE(found.installerSize, 3000000000LL);
  QCOMPARE(found.installerSha256, sha.toLatin1());

  // Anything off: the release is still offered, without an installer.
  const QList<std::pair<QString, QJsonValue>> bad{
      {"name", "Hodeia-1.1-x64.exe"},
      {"state", "starter"},
      {"size", 0},
      {"digest", QJsonValue::Null},
      {"digest", "md5:abc"},
      {"browser_download_url", "https://example.org/Hodeia-1.2-x64.exe"}};
  for (const auto &[key, value] : bad) {
    QJsonObject asset = good;
    asset[key] = value;
    const auto r = pick(asset);
    QCOMPARE(r.version, QString("1.2"));
    QVERIFY2(r.installerUrl.isEmpty(), qPrintable(key));
  }
  // A newer release without installer must not keep the older one's.
  QJsonObject older = release("v1.2");
  older["assets"] = QJsonArray{good};
  const auto newer =
      UpdateChecker::newestRelease({older, release("v1.3")}, "1.0");
  QCOMPARE(newer.version, QString("1.3"));
  QVERIFY(newer.installerUrl.isEmpty());
}

QTEST_GUILESS_MAIN(TestUpdateChecker)
#include "tst_updatechecker.moc"
