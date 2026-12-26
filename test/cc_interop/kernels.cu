#include "kernels.h"
#include "offset.h"

__global__ void add_offset_kernel(int *data, int size, int by) {
    int i = blockIdx.x * blockDim.x + threadIdx.x;
    if (i < size) {
        data[i] += by;
    }
}

int offset_on_host(int value) { return offset(value); }

void add_offset(int *data, int size, int value) {
    add_offset_kernel<<<(size + 255) / 256, 256>>>(data, size, offset(value));
}
