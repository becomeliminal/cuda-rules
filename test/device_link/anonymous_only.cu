// Only code in an anonymous namespace: nothing here is visible outside this
// file.
namespace {

__device__ float twice(float x) { return 2.0f * x; }

__global__ void fill_twice(float* x, float value, int n) {
  int i = blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) {
    x[i] = twice(value);
  }
}

// Kept though nothing calls it, so the launch is compiled.
__attribute__((used)) void launch_fill_twice(float* x, int n) {
  fill_twice<<<(n + 255) / 256, 256>>>(x, 1.0f, n);
}

}  // namespace
