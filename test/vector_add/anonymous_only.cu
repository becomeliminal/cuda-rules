// Only code in an anonymous namespace: a kernel launched from a template, and
// nothing visible outside this file.
namespace {

__global__ void fill(float* x, float value, int n) {
  int i = blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) {
    x[i] = value;
  }
}

template <typename T>
void launch_fill(T* x, T value, int n) {
  fill<<<(n + 255) / 256, 256>>>(x, value, n);
}

// Kept though nothing calls it, so the launch is compiled.
__attribute__((used)) void fill_ones(float* x, int n) { launch_fill(x, 1.0f, n); }

}  // namespace
