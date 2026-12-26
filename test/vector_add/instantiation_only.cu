// Only an explicit template instantiation, whose symbols are weak: the file
// defines no external non-weak symbol.
template <typename T>
__global__ void scale(T* x, T factor, int n) {
  int i = blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) {
    x[i] *= factor;
  }
}

template __global__ void scale<float>(float* x, float factor, int n);
