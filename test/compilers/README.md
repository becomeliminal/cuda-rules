# The compiler matrix

This package builds the plugin's test sources once with each pair of compilers
the plugin supports. For a pair `P` it has:

| Target | What it proves |
| -- | -- |
| `P_kernels`, `P_load_test` | `test/vector_add` compiles, links into a shared object with nothing undefined, loads with no GPU driver, and holds `sm_90` machine code only |
| `P_determinism_test` | Two builds of the same sources give the same objects |
| `P_rdc_kernels`, `P_device_link`, `P_device_link_test` | A kernel calls a device function of another source: the two are device-linked, load, and hold one device image |
| `P_program`, `P_program_test` | The same two sources in a `cuda_binary`: the program links, with one device image |
| `P_library_program`, `P_library_program_test` | The device function in a device library, `libs` of the `cuda_device_link`: the program links it too |
| `P_torch_extension`, `P_torch_extension_test`, `P_torch_package` | `test/torch_extension` compiles against torch's headers, together with the device-linked kernels, defines its `PyInit_`, holds both device images, and packages |

| Device compiler | Host compiler | `P` | Result |
| -- | -- | -- | -- |
| nvcc 13.2.78 | gcc 14.3.0 | `nvcc_gcc` | Passes. The default. |
| nvcc 13.2.78 | clang 23.1.8 | `nvcc_clang` | Passes, with `-allow-unsupported-compiler`, which `please_cuda` adds. |
| clang 23.1.8 | clang 23.1.8 | `clang_clang` | Passes. |
| nvcc 13.2.78 | zig cc 0.17.0 | none | Fails: nvcc 13.2 rejects it. |

## Why zig is not supported

`zig c++` is a C++ compiler in one small download, so it would make a convenient
host compiler, but it does not work with CUDA. zig 0.17.0 is clang 22.1.8 with
LLVM's C++ library, libc++. nvcc 13.2.78 fails to compile a file of one kernel
with it three times over, each error seen once the one before it is overridden:

1. `crt/host_config.h` stops at clang 21:

   ```
   #error -- unsupported clang version!
   ```

   `-allow-unsupported-compiler` overrides it.

2. `crt/host_defines.h` refuses libc++ on x86-64:

   ```
   #error "libc++ is not supported on x86 system"
   ```

   Defining `_ALLOW_UNSUPPORTED_LIBCPP` overrides it.

3. `crt/math_functions.h` does not compile against libc++ and zig's glibc
   headers. Nothing overrides that:

   ```
   namespace "std" has no member "__promote"
   exception specification is incompatible
   ```

   the second for `rsqrt`.

Nor can zig be the device compiler: `zig c++ -x cuda` answers
`language not recognized: "cuda"`.
