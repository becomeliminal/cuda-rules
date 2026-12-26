#include <cuda_runtime.h>

#include "vector_add.h"

extern "C" const char* vector_add_error_string(int error) {
  return cudaGetErrorString(static_cast<cudaError_t>(error));
}
