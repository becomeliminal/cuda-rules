#include <cuda_runtime.h>

#include "device_link.h"

// Defined in scale.cu.
extern __device__ float device_link_scale(float);

static constexpr int kThreadsPerBlock = 256;

__global__ void apply(float* out, const float* in, int n) {
  int i = blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) {
    out[i] = device_link_scale(in[i]);
  }
}

extern "C" int device_link_apply(float* out, const float* in, int n) {
  int blocks = (n + kThreadsPerBlock - 1) / kThreadsPerBlock;
  apply<<<blocks, kThreadsPerBlock>>>(out, in, n);
  return static_cast<int>(cudaGetLastError());
}
