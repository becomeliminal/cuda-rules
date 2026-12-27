#include "standard.h"

template <Word T>
__device__ T twice(T x) {
    return x + x;
}

__global__ void twice_kernel(float* x) { *x = twice(*x); }

void launch_twice(float* x) { twice_kernel<<<1, 1>>>(x); }
