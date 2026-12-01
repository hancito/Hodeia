#ifndef CUDADEVICES_H
#define CUDADEVICES_H

#include <QByteArray>
#include <QList>

/// Hides from CUDA the NVIDIA GPUs that ggml-cuda has no kernels for.
///
/// CUDA 13 dropped Maxwell, Pascal and Volta.  ggml-cuda registers every GPU
/// the driver lists all the same, and aborts the process at the first
/// operation on one of them.  Hidden from CUDA, they are used through Vulkan.
namespace CudaDevices {

struct Gpu {
  QByteArray uuid; ///< "GPU-…", as accepted by CUDA_VISIBLE_DEVICES
  QByteArray name;
  int major = 0; ///< CUDA compute capability, e.g. 8.6
  int minor = 0;
};

/// Turing: the oldest architecture of llama.cpp's list for CUDA 13.
inline constexpr int kMinMajor = 7;
inline constexpr int kMinMinor = 5;

bool isSupported(const Gpu &gpu);

/// The CUDA_VISIBLE_DEVICES value that leaves only the supported GPUs; null
/// when there is nothing to hide, "-1" when there is nothing to leave.
QByteArray visibleDevices(const QList<Gpu> &gpus);

/// Set CUDA_VISIBLE_DEVICES if needed.  To call before ggml's backends are
/// loaded: CUDA reads it once, when it is initialized.  Only the first call
/// does something; a value set by the user is kept.
void hideUnsupported();

} // namespace CudaDevices

#endif // CUDADEVICES_H
