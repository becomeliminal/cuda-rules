// Runs the device-linked kernel over 2^20 floats and checks every result.
// Prints "ok" and exits 0 only when all of them are right.
#include <cuda_runtime.h>

#include <cstddef>
#include <cstdio>
#include <vector>

#include "device_link.h"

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

// Runs device_link_apply over in, in host memory, into out. Returns the first
// CUDA error.
static cudaError_t Apply(const std::vector<float>& in,
                         std::vector<float>* out) {
  const std::size_t bytes = in.size() * sizeof(float);
  float* device_in = nullptr;
  float* device_out = nullptr;

  cudaError_t error = cudaMalloc(&device_in, bytes);
  if (error == cudaSuccess) {
    error = cudaMalloc(&device_out, bytes);
  }
  if (error == cudaSuccess) {
    error = cudaMemcpy(device_in, in.data(), bytes, cudaMemcpyHostToDevice);
  }
  if (error == cudaSuccess) {
    error = static_cast<cudaError_t>(device_link_apply(
        device_out, device_in, static_cast<int>(in.size())));
  }
  if (error == cudaSuccess) {
    // Waits for the kernel, and returns its error if it failed.
    error = cudaMemcpy(out->data(), device_out, bytes, cudaMemcpyDeviceToHost);
  }

  // Freeing a null pointer does nothing.
  const cudaError_t free_in = cudaFree(device_in);
  const cudaError_t free_out = cudaFree(device_out);
  if (error == cudaSuccess) {
    error = free_in;
  }
  if (error == cudaSuccess) {
    error = free_out;
  }
  return error;
}

int main() {
  if (!DeviceRunsSm90()) {
    return 1;
  }

  // Every value here and in the result is a multiple of a half below 2^20, so
  // each is an exact float.
  constexpr int kCount = 1 << 20;
  std::vector<float> in(kCount);
  std::vector<float> out(kCount);
  for (int i = 0; i < kCount; i++) {
    in[i] = 0.5f * static_cast<float>(i);
  }

  const cudaError_t error = Apply(in, &out);
  if (error != cudaSuccess) {
    std::fprintf(stderr, "device_link_apply: %s\n", cudaGetErrorString(error));
    return 1;
  }
  for (int i = 0; i < kCount; i++) {
    const float want = 2.0f * in[i];
    if (out[i] != want) {
      std::fprintf(stderr, "out[%d] is %f, not %f\n", i, out[i], want);
      return 1;
    }
  }
  std::puts("ok");
  return 0;
}
