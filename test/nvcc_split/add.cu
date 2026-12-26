#include "add.h"

__global__ void add(const float* a, const float* b, float* out, int n) {
  int i = blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) {
    out[i] = add_one(a[i], b[i]);
  }
}

// Host code only: changing the number rebuilds this file's ptx and host
// actions, and no cubin.
int add_host_version() { return 1 + add_header_version(); }

void launch_add(const float* a, const float* b, float* out, int n) { add<<<(n + 255) / 256, 256>>>(a, b, out, n); }
