#include "vector_add_kernel.h"

#include <c10/cuda/CUDAException.h>
#include <c10/cuda/CUDAGuard.h>
#include <c10/cuda/CUDAStream.h>
#include <cuda_runtime.h>

namespace {

__global__ void add_kernel(const float* a, const float* b, float* out, int64_t n) {
    int64_t i = static_cast<int64_t>(blockIdx.x) * blockDim.x + threadIdx.x;
    if (i < n) {
        out[i] = a[i] + b[i];
    }
}

}  // namespace

at::Tensor vector_add(const at::Tensor& a, const at::Tensor& b) {
    TORCH_CHECK(a.is_cuda() && b.is_cuda(), "vector_add: both tensors must be on a GPU");
    TORCH_CHECK(a.device() == b.device(), "vector_add: the tensors are on different GPUs");
    TORCH_CHECK(a.sizes() == b.sizes(), "vector_add: the tensors have different shapes");
    TORCH_CHECK(a.scalar_type() == at::kFloat && b.scalar_type() == at::kFloat, "vector_add: float32 only");
    c10::cuda::CUDAGuard guard(a.device());
    at::Tensor x = a.contiguous();
    at::Tensor y = b.contiguous();
    at::Tensor out = at::empty_like(x);
    int64_t n = x.numel();
    if (n > 0) {
        constexpr int64_t kBlock = 256;
        dim3 grid(static_cast<unsigned int>((n + kBlock - 1) / kBlock));
        cudaStream_t stream = c10::cuda::getCurrentCUDAStream();
        add_kernel<<<grid, static_cast<unsigned int>(kBlock), 0, stream>>>(
            x.const_data_ptr<float>(), y.const_data_ptr<float>(), out.mutable_data_ptr<float>(), n);
        C10_CUDA_KERNEL_LAUNCH_CHECK();
    }
    return out;
}
