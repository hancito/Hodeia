#include "cudadevices.h"

#include <QDebug>
#include <QLibrary>
#include <mutex>
#include <optional>

#ifdef Q_OS_WIN
#include <QDir>
#include <windows.h>
#endif

namespace {

/* The few NVML (NVIDIA driver library) calls needed.  NVML and not CUDA: the
   query must not initialize CUDA, which would read CUDA_VISIBLE_DEVICES.  */
using NvmlDevice = void *;
using InitFn = int (*)();
using ShutdownFn = int (*)();
using CountFn = int (*)(unsigned int *);
using HandleFn = int (*)(unsigned int, NvmlDevice *);
using TextFn = int (*)(NvmlDevice, char *, unsigned int);
using CapabilityFn = int (*)(NvmlDevice, int *, int *);
constexpr int kNvmlSuccess = 0;

bool loadNvml(QLibrary &lib) {
#ifdef Q_OS_WIN
  // By full path: never a DLL of the current folder.
  wchar_t dir[MAX_PATH] = {};
  const UINT n = GetSystemDirectoryW(dir, MAX_PATH);
  if (n > 0 && n < MAX_PATH) {
    lib.setFileName(QString::fromWCharArray(dir) + "\\nvml.dll");
    if (lib.load())
      return true;
  }
  const QString programs = qEnvironmentVariable("ProgramW6432");
  if (!QDir::isAbsolutePath(programs))
    return false;
  lib.setFileName(programs + "\\NVIDIA Corporation\\NVSMI\\nvml.dll");
  return lib.load();
#else
  lib.setFileNameAndVersion("nvidia-ml", 1);
  return lib.load();
#endif
}

/// Every NVIDIA GPU, or nothing if one of them could not be read: a partial
/// list would hide the missing ones.
std::optional<QList<CudaDevices::Gpu>> listGpus() {
  QLibrary lib;
  if (!loadNvml(lib))
    return std::nullopt; // no NVIDIA driver
  const auto init = reinterpret_cast<InitFn>(lib.resolve("nvmlInit_v2"));
  const auto shutdown =
      reinterpret_cast<ShutdownFn>(lib.resolve("nvmlShutdown"));
  const auto count =
      reinterpret_cast<CountFn>(lib.resolve("nvmlDeviceGetCount_v2"));
  const auto handle =
      reinterpret_cast<HandleFn>(lib.resolve("nvmlDeviceGetHandleByIndex_v2"));
  const auto uuid = reinterpret_cast<TextFn>(lib.resolve("nvmlDeviceGetUUID"));
  const auto name = reinterpret_cast<TextFn>(lib.resolve("nvmlDeviceGetName"));
  const auto capability = reinterpret_cast<CapabilityFn>(
      lib.resolve("nvmlDeviceGetCudaComputeCapability"));
  if (!init || !shutdown || !count || !handle || !uuid || !name ||
      !capability || init() != kNvmlSuccess)
    return std::nullopt;

  std::optional<QList<CudaDevices::Gpu>> gpus = QList<CudaDevices::Gpu>{};
  unsigned int n = 0;
  if (count(&n) != kNvmlSuccess)
    gpus.reset();
  for (unsigned int i = 0; gpus && i < n; ++i) {
    NvmlDevice device = nullptr;
    char id[96] = {};
    char label[96] = {};
    CudaDevices::Gpu gpu;
    if (handle(i, &device) != kNvmlSuccess ||
        uuid(device, id, sizeof(id)) != kNvmlSuccess ||
        capability(device, &gpu.major, &gpu.minor) != kNvmlSuccess) {
      gpus.reset();
      break;
    }
    name(device, label, sizeof(label)); // for the log only
    gpu.uuid = id;
    gpu.name = label;
    gpus->append(gpu);
  }
  shutdown();
  return gpus;
}

} // namespace

bool CudaDevices::isSupported(const Gpu &gpu) {
  return gpu.major > kMinMajor ||
         (gpu.major == kMinMajor && gpu.minor >= kMinMinor);
}

QByteArray CudaDevices::visibleDevices(const QList<Gpu> &gpus) {
  QByteArrayList supported;
  for (const Gpu &gpu : gpus)
    if (isSupported(gpu))
      supported.append(gpu.uuid);
  if (supported.size() == gpus.size())
    return {};
  return supported.isEmpty() ? QByteArray("-1") : supported.join(',');
}

void CudaDevices::hideUnsupported() {
  static std::once_flag once;
  std::call_once(once, []() {
    if (qEnvironmentVariableIsSet("CUDA_VISIBLE_DEVICES"))
      return;
    const auto gpus = listGpus();
    if (!gpus)
      return;
    for (const Gpu &gpu : *gpus)
      qInfo().noquote() << "[CudaDevices]" << gpu.name << "compute capability"
                        << QString("%1.%2").arg(gpu.major).arg(gpu.minor)
                        << (isSupported(gpu)
                                ? "— CUDA"
                                : "— too old for CUDA 13, Vulkan is used");
    const QByteArray visible = visibleDevices(*gpus);
    if (!visible.isNull())
      qputenv("CUDA_VISIBLE_DEVICES", visible);
  });
}
