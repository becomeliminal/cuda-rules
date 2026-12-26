// The function test/cuda_test compiles: a kernel's host launcher.
#ifndef SAXPY_H_
#define SAXPY_H_

#ifdef __cplusplus
extern "C" {
#endif

// Sets y[i] to a * x[i] + y[i] on the GPU, for the n floats at x and y, in
// host memory. Returns the first CUDA error, a cudaError_t as an int, or 0.
int cuda_test_saxpy(float a, const float* x, float* y, int n);

#ifdef __cplusplus
}
#endif

#endif  // SAXPY_H_
