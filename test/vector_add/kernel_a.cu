#include <cuda_runtime.h>

#include "common.h"
#include "vector_add.h"

__global__ void add(const float* a, const float* b, float* out, int n) {
  int i = blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) {
    out[i] = a[i] + b[i];
  }
}

extern "C" int vector_add(const float* a, const float* b, float* out, int n) {
  int blocks = (n + kThreadsPerBlock - 1) / kThreadsPerBlock;
  add<<<blocks, kThreadsPerBlock>>>(a, b, out, n);
  return static_cast<int>(cudaGetLastError());
}
