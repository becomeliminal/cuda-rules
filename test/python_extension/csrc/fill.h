#pragma once

#include <cuda_runtime.h>

// Sets each of data's elements to value, on the GPU.
cudaError_t fill(float* data, int size, float value);
