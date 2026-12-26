subinclude("//build_defs:cuda")

subinclude("//toolkit/redist:" + CONFIG.CUDA.CUDA_VERSION)

cuda_toolkit(
    name = "toolkit",
    components = [
        "cuda_nvcc",
        "cuda_cccl",
        "cuda_crt",
        "cuda_cuobjdump",
        "cuda_nvml_dev",
        "cuda_profiler_api",
        "cuda_cudart",
        "cuda_nvrtc",
        "cuda_nvtx",
        "libcublas",
        "libcufft",
        "libcurand",
        "libcusolver",
        "libcusparse",
        "libnvjitlink",
        "libnvvm",
    ],
    redist = CUDA_REDIST,
    version = CONFIG.CUDA.CUDA_VERSION,
)

# The CUDA runtime as a C++ library, for the cc_binary, cc_test or
# cc_shared_object that links a cuda_library, with the system libraries it
# needs. It loads the GPU driver itself.
genrule(
    name = "cudart_static",
    srcs = [CONFIG.CUDA.TOOLKIT],
    outs = ["libcudart_static.a"],
    cmd = 'cp "$SRCS/lib/libcudart_static.a" "$OUT"',
    labels = [
        "cc:ld:-ldl",
        "cc:ld:-lpthread",
        "cc:ld:-lrt",
    ],
    visibility = ["PUBLIC"],
)
