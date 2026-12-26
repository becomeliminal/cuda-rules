// Runs the saxpy kernel over 2^20 floats and checks every result. Prints "ok"
// and exits 0 only when all of them are right.
#include <cuda_runtime.h>

#include <cstdio>
#include <vector>

#include "saxpy.h"

// Whether device 0 can run what this test is built from: machine code for
// sm_90 only. Says why when it cannot.
static bool DeviceRunsSm90() {
  int count = 0;
  cudaError_t error = cudaGetDeviceCount(&count);
  if (error != cudaSuccess) {
    std::fprintf(stderr, "cudaGetDeviceCount: %s\n", cudaGetErrorString(error));
    return false;
  }
  if (count == 0) {
    std::fprintf(stderr, "cudaGetDeviceCount: no GPU\n");
    return false;
  }
  cudaDeviceProp properties;
  error = cudaGetDeviceProperties(&properties, 0);
  if (error != cudaSuccess) {
    std::fprintf(stderr, "cudaGetDeviceProperties: %s\n",
                 cudaGetErrorString(error));
    return false;
  }
  if (properties.major != 9) {
    std::fprintf(stderr,
                 "%s has compute capability %d.%d; this test is built for "
                 "sm_90 only\n",
                 properties.name, properties.major, properties.minor);
    return false;
  }
  return true;
}

int main() {
  if (!DeviceRunsSm90()) {
    return 1;
  }

  // Every value here and in the result is a whole number below 2^24, so each
  // is an exact float.
  constexpr int kCount = 1 << 20;
  std::vector<float> x(kCount);
  std::vector<float> y(kCount, 1.0f);
  for (int i = 0; i < kCount; i++) {
    x[i] = static_cast<float>(i);
  }

  const int error = cuda_test_saxpy(2.0f, x.data(), y.data(), kCount);
  if (error != 0) {
    std::fprintf(stderr, "cuda_test_saxpy: %s\n",
                 cudaGetErrorString(static_cast<cudaError_t>(error)));
    return 1;
  }
  for (int i = 0; i < kCount; i++) {
    const float want = 2.0f * static_cast<float>(i) + 1.0f;
    if (y[i] != want) {
      std::fprintf(stderr, "y[%d] is %f, not %f\n", i, y[i], want);
      return 1;
    }
  }
  std::puts("ok");
  return 0;
}
