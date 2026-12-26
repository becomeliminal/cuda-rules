#include "saxpy.h"

#include <cuda_runtime.h>

#include <cstddef>

static constexpr int kThreadsPerBlock = 256;

__global__ void saxpy(float a, const float* x, float* y, int n) {
  int i = blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) {
    y[i] = a * x[i] + y[i];
  }
}

extern "C" int cuda_test_saxpy(float a, const float* x, float* y, int n) {
  const std::size_t bytes = static_cast<std::size_t>(n) * sizeof(float);
  float* device_x = nullptr;
  float* device_y = nullptr;

  cudaError_t error = cudaMalloc(&device_x, bytes);
  if (error == cudaSuccess) {
    error = cudaMalloc(&device_y, bytes);
  }
  if (error == cudaSuccess) {
    error = cudaMemcpy(device_x, x, bytes, cudaMemcpyHostToDevice);
  }
  if (error == cudaSuccess) {
    error = cudaMemcpy(device_y, y, bytes, cudaMemcpyHostToDevice);
  }
  if (error == cudaSuccess) {
    const int blocks = (n + kThreadsPerBlock - 1) / kThreadsPerBlock;
    saxpy<<<blocks, kThreadsPerBlock>>>(a, device_x, device_y, n);
    error = cudaGetLastError();
  }
  if (error == cudaSuccess) {
    // Waits for the kernel, and returns its error if it failed.
    error = cudaMemcpy(y, device_y, bytes, cudaMemcpyDeviceToHost);
  }

  // Freeing a null pointer does nothing.
  const cudaError_t free_x = cudaFree(device_x);
  const cudaError_t free_y = cudaFree(device_y);
  if (error == cudaSuccess) {
    error = free_x;
  }
  if (error == cudaSuccess) {
    error = free_y;
  }
  return static_cast<int>(error);
}
