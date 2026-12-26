// The functions test/vector_add compiles: two kernels with host launchers in
// .cu files, and a C++ file that only calls the CUDA runtime.
#ifndef VECTOR_ADD_H_
#define VECTOR_ADD_H_

#ifdef __cplusplus
extern "C" {
#endif

// Adds a and b, n floats each in device memory, into out. Returns a
// cudaError_t as an int.
int vector_add(const float* a, const float* b, float* out, int n);

// Multiplies the n floats at x, in device memory, by factor. Returns a
// cudaError_t as an int.
int vector_scale(float* x, float factor, int n);

// Returns the CUDA runtime's description of a cudaError_t.
const char* vector_add_error_string(int error);

#ifdef __cplusplus
}
#endif

#endif  // VECTOR_ADD_H_
