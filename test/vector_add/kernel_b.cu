#include <cuda_runtime.h>

#include "vector_add.h"

__global__ void scale(float* x, float factor, int n) {
  int i = blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) {
    x[i] *= factor;
  }
}

extern "C" int vector_scale(float* x, float factor, int n) {
  scale<<<(n + 127) / 128, 128>>>(x, factor, n);
  return static_cast<int>(cudaGetLastError());
}
