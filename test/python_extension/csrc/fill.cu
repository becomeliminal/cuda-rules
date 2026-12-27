#include "fill.h"

__global__ void fill_kernel(float* data, int size, float value) {
    int i = blockIdx.x * blockDim.x + threadIdx.x;
    if (i < size) {
        data[i] = value;
    }
}

cudaError_t fill(float* data, int size, float value) {
    fill_kernel<<<(size + 255) / 256, 256>>>(data, size, value);
    return cudaGetLastError();
}
