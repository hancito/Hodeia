// Unit tests for CudaDevices: which GPUs are hidden from CUDA (no driver).

#include "cudadevices.h"

#include <QtTest>

using CudaDevices::Gpu;

namespace {
const Gpu kMaxwell{"GPU-m", "GTX 970", 5, 2};
const Gpu kPascal{"GPU-p", "GTX 1080", 6, 1};
const Gpu kVolta{"GPU-v", "Titan V", 7, 0};
const Gpu kXavier{"GPU-x", "Xavier", 7, 2};
const Gpu kTuring{"GPU-t", "RTX 2080", 7, 5};
const Gpu kAmpere{"GPU-a", "RTX 3080", 8, 6};
const Gpu kBlackwell{"GPU-b", "RTX 5080", 12, 0};
} // namespace

class TestCudaDevices : public QObject {
  Q_OBJECT

private slots:
  void supported() {
    for (const Gpu &g : {kMaxwell, kPascal, kVolta, kXavier})
      QVERIFY2(!CudaDevices::isSupported(g), g.name.constData());
    for (const Gpu &g : {kTuring, kAmpere, kBlackwell})
      QVERIFY2(CudaDevices::isSupported(g), g.name.constData());
  }

  void nothingToHide() {
    QVERIFY(CudaDevices::visibleDevices({}).isNull());
    QVERIFY(CudaDevices::visibleDevices({kTuring}).isNull());
    QVERIFY(CudaDevices::visibleDevices({kAmpere, kBlackwell}).isNull());
  }

  void allHidden() {
    QCOMPARE(CudaDevices::visibleDevices({kPascal}), QByteArray("-1"));
    QCOMPARE(CudaDevices::visibleDevices({kMaxwell, kVolta}), QByteArray("-1"));
  }

  void mixed() {
    QCOMPARE(CudaDevices::visibleDevices({kPascal, kAmpere}),
             QByteArray("GPU-a"));
    QCOMPARE(CudaDevices::visibleDevices({kTuring, kVolta, kBlackwell}),
             QByteArray("GPU-t,GPU-b"));
  }

  // A value set by the user is kept, whatever the GPUs are.
  void userValueKept() {
    qputenv("CUDA_VISIBLE_DEVICES", "0");
    CudaDevices::hideUnsupported();
    QCOMPARE(qgetenv("CUDA_VISIBLE_DEVICES"), QByteArray("0"));
  }
};

QTEST_GUILESS_MAIN(TestCudaDevices)
#include "tst_cudadevices.moc"
