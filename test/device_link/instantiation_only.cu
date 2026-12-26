// Only an explicit template instantiation, for the type SCALE_TYPE names: the
// file defines no external non-weak symbol.
template <typename T>
__global__ void scale_each(T* x, T factor, int n) {
  int i = blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) {
    x[i] *= factor;
  }
}

template __global__ void scale_each<SCALE_TYPE>(SCALE_TYPE* x, SCALE_TYPE factor, int n);
