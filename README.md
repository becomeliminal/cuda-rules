# CUDA rules for Please

Build CUDA code with [Please](https://please.build), the way it builds
everything else: CUDA libraries and programs, and Python extensions, with torch
or without.

- **No CUDA and no compiler to install.** The CUDA toolkit, gcc and clang are
  downloads pinned by sha256, and none on the machine is used.
- **Precise rebuilds.** Each source is compiled on its own, and sees only the
  headers it includes. Changing a header recompiles the sources that include it,
  and no others.
- **The same output everywhere.** The same sources give the same bytes in
  whichever directory, and on whichever machine, they are built (debug
  information aside), so a shared cache works.
- **Local or remote.** Builds run on a Linux machine, or on a server of the
  [Remote Execution API](https://github.com/bazelbuild/remote-apis). Building
  needs no GPU.

| Rule | What it builds |
| -- | -- |
| [`cuda_library`](#cuda_library) | One object for each `.cu` or `.cpp` source |
| [`cuda_device_link`](#cuda_device_link) | The device link of kernels that call device functions in other files |
| [`cuda_binary`](#cuda_binary) | A CUDA program |
| [`cuda_test`](#cuda_test) | A CUDA program run as a test, on a machine with a GPU |
| [`torch_headers`](#torch_headers), [`torch_extension`](#torch_extension) | A Python extension module over torch, as torch's `CUDAExtension` builds it |
| [`python_headers`](#python_headers), [`python_extension`](#python_extension) | A Python extension module that does not use torch |
| [`python_extension_package`](#python_extension_package) | Those modules and their Python sources, installed and as a wheel |
| [`cuda_repo`](#cuda_repo), [`cuda_repo_download`](#cuda_repo_download), [`cuda_repo_files`](#cuda_repo_files) | A third-party package, fetched and built from its source |
| [`cuda_toolkit`](#cuda_toolkit) | A CUDA toolkit, from the components of NVIDIA's you name |

They also link to and from the C++ libraries of
[cc-rules](https://github.com/please-build/cc-rules): see
[C++ libraries and programs](#c-libraries-and-programs).

## Basic usage

First add the plugin to your project. In `plugins/BUILD`:

```python
plugin_repo(
    name = "cuda",
    owner = "becomeliminal",
    plugin = "cuda-rules",
    revision = "v2.0.0",
)
```

Then add the plugin config to your `.plzconfig`:

```ini
[Plugin "cuda"]
Target = //plugins:cuda
CudaVersion = 13.2.1
Archs = sm_90
```

`Archs` is the GPU generation to compile for: `sm_90` is Hopper (H100). Use
your own GPU's, or repeat the key for several.

You can then compile a CUDA program like so:

```c++
// hello/main.cu
#include <cstdio>

__global__ void answer(int* out) { *out = 42; }

int main() {
  int* device = nullptr;
  int host = 0;
  cudaMalloc(&device, sizeof host);
  answer<<<1, 1>>>(device);
  cudaError_t error = cudaMemcpy(&host, device, sizeof host, cudaMemcpyDeviceToHost);
  if (error != cudaSuccess) {
    std::fprintf(stderr, "%s\n", cudaGetErrorString(error));
    return 1;
  }
  std::printf("%d\n", host);
  return 0;
}
```

```python
# hello/BUILD
subinclude("///cuda//build_defs:cuda")

cuda_binary(
    name = "hello",
    srcs = [],
    main = "main.cu",
)
```

`plz build //hello` builds it, on a machine with or without a GPU. On one with a
GPU, `plz run //hello` prints `42`.

Kernels that several programs share go in a `cuda_library`, and a `cuda_test`
runs them on a GPU:

```python
# kernels/BUILD
subinclude("///cuda//build_defs:cuda")

cuda_library(
    name = "kernels",
    srcs = ["kernels.cu"],
    hdrs = ["kernels.h"],
    visibility = ["PUBLIC"],
)

cuda_test(
    name = "kernels_test",
    srcs = [],
    main = "kernels_test.cu",
    deps = [":kernels"],
)
```

Each rule has its own section below.

## Compatibility

- Please 17.34.0 or later.
- Linux on x86-64, to build on or as the remote execution workers. NVIDIA's
  toolkit and the compilers are programs for it.
- `curl`, `tar` and `xz`, which download and unpack them.
- About 5 GB of disk, or 6 GB with clang. The first build downloads 2.0 GB of
  toolkit ([80 MB](#cuda_toolkit) without the math libraries) and 93 MB of gcc,
  and, only when a target asks for it, 2.0 GB of clang.
- To run what you build: a GPU and NVIDIA's driver.

The toolkit is downloaded from NVIDIA, under the licence it ships with.

## How it works

Each source is built in two stages:

- a **scan** runs the preprocessor with the source's flags, over every header
  the target can see, and writes a **mirror**: a directory holding copies of
  exactly the headers the source includes;
- a **compile** has as its inputs the source, its mirror, the toolkit and the
  host compiler. nvcc's compile of a `.cu` source is itself
  [split into its steps](#nvccs-steps).

A header the source does not include never reaches its compile, so a change to
one leaves the compile a cache hit.

The rules run `please_cuda`, a small C program in this repository
(`tools/please_cuda`), which decides everything inside an action: the compiler
command, its flags and its environment. Its release for your machine is
downloaded, pinned by sha256 like the rest.

### Building from a Mac, or with other remote workers

A machine that is not Linux on x86-64 can build with remote execution workers
that are. `please_cuda` then has to be the workers' build of it, not the
machine's own:

```ini
[Plugin "cuda"]
PleaseCudaTool = ///cuda//tools:please_cuda_linux_amd64
```

`///cuda//tools/please_cuda` is the tool built from source instead, which needs
cc-rules.

## Configuration

| Key | Default | Meaning |
| -- | -- | -- |
| `CudaVersion` | required | The CUDA version of the plugin's toolkit: which manifest, `toolkit/redist/<version>.build_defs`, it downloads. |
| `Toolkit` | `//toolkit:toolkit` | The `cuda_toolkit` every rule compiles with. |
| `DeviceCompiler` | `nvcc` | What compiles `.cu` files, `nvcc` or `clang`. `clang` is `HostCompiler`, which must then be a clang. |
| `HostCompiler` | `//compilers:gcc\|g++` | A target whose output is the host C++ compiler, a gcc or a clang: it compiles `.cpp` files, compiles the host half of a `.cu` for `nvcc` (`--compiler-bindir`), and links. |
| `Archs` | none | The GPU generations, each `sm_NN` (machine code) or `compute_NN` (PTX, `nvcc` only). Repeat the key for several. A `cuda_library` with a `.cu` source fails to parse when neither this nor its `archs` names one. |
| `DefaultCudaFlags` | `-O3 -std=c++17` | Flags every `.cu` compile gets, before the target's `cuda_flags`. |
| `DefaultCxxFlags` | `-O3 -std=c++17` | Flags every `.cpp` compile gets, before the target's `cxx_flags`. |
| `CompileSlots` | `4` | For [remote execution](#remote-execution): the `slots` property each compile, device link and program link asks for, and the default of `cuda_library`'s `compile_slots`. |
| `PleaseCudaTool` | `//tools:please_cuda` | The `please_cuda` executable every action runs: the released binary for the host. |

A default label is the plugin's own target, which a BUILD file of yours names
`///cuda//…`.

## Compilers

Every compiler the rules run is a pinned download, never a program found on the
machine:

| Compiler | Target | What it is |
| -- | -- | -- |
| `nvcc` | `Toolkit` | NVIDIA's, of `CudaVersion` |
| gcc 14.3.0 | `//compilers:gcc\|g++` | Bootlin's `x86-64--glibc--stable-2025.08-1`: binutils 2.43.1, glibc 2.41 |
| clang 23.1.8 | `//compilers:clang\|clang++` | LLVM's release archive, set up to use a copy of the gcc above for its C++ library, C library and linker |

`DeviceCompiler` and `HostCompiler` choose the pair for every target;
`device_compiler` and `host_compiler` choose it for one, as `archs` does for
`Archs`:

```python
cuda_library(
    name = "vector_add_clang",
    srcs = [
        "host.cpp",
        "kernel.cu",
    ],
    hdrs = ["vector_add.h"],
    device_compiler = "clang",
    host_compiler = "///cuda//compilers:clang|clang++",
)
```

(`vector_add/BUILD` [below](#cuda_library), with its sources.)

`test/compilers` builds the plugin's test sources with every pair:

| Device compiler | Host compiler | Supported |
| -- | -- | -- |
| nvcc | gcc | Yes, the default. torch's wheels use the same C++ library |
| nvcc | clang | Yes |
| clang | clang | Yes |
| clang | gcc | No: clang compiles both halves of a `.cu` itself, so it is the host compiler too |
| nvcc | zig cc | No: nvcc 13.2's headers reject it (`test/compilers/README.md`) |

What they link may need glibc 2.41 and gcc 14's libstdc++, or newer, where it
runs.

`please_cuda` asks the host compiler what it is, by the macros it predefines.
To use another, name a target whose output is a gcc or a clang. nvcc 13.2
accepts gcc up to 15 and clang up to 21, and `please_cuda` gives it
`-allow-unsupported-compiler` for a clang only, so a gcc that is too new still
fails. When the label names an entry point (`:target|g++`), the headers and
libraries anywhere in the target's output are taken to be the compiler's own;
when it names a program alone, those beside the program are.

With `clang` as the device compiler:

- Each GPU generation is an `--offload-arch`, and `compute_NN` fails: clang
  ships machine code only.
- `-idirafter <toolkit>/include/cccl` is added when the toolkit has that
  directory. CUDA 13 keeps thrust, cub and libcu++ there; nvcc adds it itself,
  from its `nvcc.profile`, and clang adds `<toolkit>/include` alone. It comes
  after `<toolkit>/include`, as it does for nvcc. torch's headers need it.
- clang 23.1.8 does not compile CUDA 13.2's `cuda/std/string_view`
  (`deduction guides may only be annotated with '__host__ __device__'`). So
  `cub/cub.cuh`, and thrust's containers and algorithms such as
  `thrust/device_vector.h` and `thrust/sort.h`, need nvcc.
  `thrust/complex.h` and cub's block primitives compile.
- Code built with `rdc` is device-linked by the link that takes the host
  objects: see [`cuda_device_link`](#cuda_device_link).
- The `.time.csv` beside an object holds its header line only: clang has no
  table of its steps.

## `cuda_library`

```c++
// vector_add/vector_add.h
#pragma once

// Adds a and b, n floats each in device memory, into out.
int vector_add(const float* a, const float* b, float* out, int n);
const char* vector_add_error(int error);
```

```c++
// vector_add/kernel.cu
#include "vector_add.h"

__global__ void add(const float* a, const float* b, float* out, int n) {
  int i = blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) {
    out[i] = a[i] + b[i];
  }
}

int vector_add(const float* a, const float* b, float* out, int n) {
  add<<<(n + 255) / 256, 256>>>(a, b, out, n);
  return cudaGetLastError();
}
```

```c++
// vector_add/host.cpp
#include <cuda_runtime.h>

#include "vector_add.h"

const char* vector_add_error(int error) {
  return cudaGetErrorString(static_cast<cudaError_t>(error));
}
```

```python
# vector_add/BUILD
subinclude("///cuda//build_defs:cuda")

cuda_library(
    name = "vector_add",
    srcs = [
        "host.cpp",
        "kernel.cu",
    ],
    hdrs = ["vector_add.h"],
    includes = ["."],
    visibility = ["PUBLIC"],
)
```

Its outputs are the objects, one for each source. `cuda_binary`,
`torch_extension` and `python_extension` link them, and so do cc-rules'
`cc_binary`, `cc_test` and `cc_shared_object`, given the CUDA runtime beside
it. A `cuda_library` and a `cc_library` may depend on each other:
[C++ libraries and programs](#c-libraries-and-programs) shows both directions.

| Argument | Meaning |
| -- | -- |
| `srcs` | The sources, each `.cu` (compiled by the device compiler) or `.cpp` (compiled by the host compiler): files of the package, a target's named outputs, such as `//pkg:sources\|a.cu`, or targets whose own names end so, such as `:a.cu`. One object each, `<name>.objs/<src>.o`, where `<src>` is the file's path in the package, or `a.cu` for either label; a `.cu` object built by one `compile` action has nvcc's `--time` table, `<name>.objs/<src>.time.csv`, beside it. Each source's actions are `_<name>#scan_<src>` and `_<name>#compile_<src>`, or, for a `.cu` source that nvcc compiles without `rdc`, [`ptx`, `cubin` and `host`](#nvccs-steps) in place of `compile`, with every character of `<src>` other than letters, digits and `_ . + -` written `%XX`, its hex code, so `v1/a.cu` is `v1%2fa.cu`. A `.cu` source whose file name holds a comma cannot be compiled. |
| `hdrs` | Headers of the target. Dependents see them, and each is copied into every mirror whether or not the scan finds it included: list here a header a source reaches by a computed `#include`. Files of the package: a header of another package comes from a target of `deps`. |
| `deps` | `cuda_library`, `cc_library` and other targets whose headers the sources compile against, and whose code whatever links this links too. Their `cc:inc:` and `cc:def:` labels become `-isystem` and `-D` flags. |
| `includes` | Include directories, relative to the package, for these sources and every dependent. |
| `defines` | Preprocessor defines, for these sources and every dependent of this plugin's rules; a [`cc_library`](#c-libraries-and-programs) does not take them. |
| `cuda_flags`, `cxx_flags` | Flags for the `.cu` and the `.cpp` compiles. They come after `DefaultCudaFlags` and `DefaultCxxFlags`, so `-std=c++20` here replaces the `-std=c++17` there; nvcc warns that it does. |
| `archs` | The GPU generations for this target, instead of `Archs`. |
| `device_compiler`, `host_compiler` | The [compilers](#compilers) for this target, instead of `DeviceCompiler` and `HostCompiler`. |
| `rdc` | Compile relocatable device code, so a kernel may call a `__device__` function another `.cu` file defines. The objects link only beside a [`cuda_device_link`](#cuda_device_link) of them. |
| `dlto` | Leave the device code as intermediate code, which the device link compiles and optimises as one program (device LTO). Needs `rdc`, and `sm_NN` archs only. |
| `compile_slots` | For [remote execution](#remote-execution): the `slots` property each compile of this library asks for, at least 1, instead of `CompileSlots`. |
| `repo`, `exclude` | The [`cuda_repo`](#cuda_repo) the library is part of. `srcs`, `hdrs` and `includes` are then paths in it, `srcs` and `hdrs` may be patterns, and `exclude` is what the patterns of `srcs` leave out. |

### nvcc's steps

One `nvcc -c` runs `cudafe++`, `cicc`, `ptxas`, `fatbinary` and the host
compiler, twice as a preprocessor. For a `.cu` source without `rdc`, those are
separate actions, and the object is the same bytes as one `nvcc -c`'s:

| Action | Runs | Reads |
| -- | -- | -- |
| `_<name>#ptx_<src>` | the preprocessor, `cudafe++` and `cicc` | the source and its mirror |
| `_<name>#cubin_<arch>_<src>`, one per `sm_NN` | `ptxas` | that arch's PTX and its `ptxas` command, both written by `ptx` |
| `_<name>#host_<src>` | `fatbinary` and the host compiler | the source, its mirror, and what the others wrote |

A change that leaves the PTX as it was, to host code only or to a header's host
code, leaves the cubins cache hits. It saves `ptxas` and no more: `cicc` reads
the source preprocessed, host code included, so it runs on any change.

`please_cuda` learns the steps from `nvcc -dryrun`, so the commands are nvcc's
own. A step it does not know fails the build, naming the line: a later nvcc
that adds one is never run without it.

A source built with `rdc`, and so with `dlto`, is compiled by one `nvcc -c`, and
one that clang compiles by one `clang++ -c`.

Each compiler run gets an environment built from scratch: `PATH`, with the
toolkit's `bin` first, `TMPDIR`, and a `PWD` that reads the same in every build
directory, since nvcc writes it into LTO code. Nothing else reaches it, so no
`CUDA_HOME`, `CUDA_PATH`, `NVCC_*_FLAGS` or `CPATH` on the machine changes an
object. Every compiler is run by its path, and finds its own programs beside
itself: an empty `PATH` is enough.

### The same bytes on every build

Without debug information, every object is the same bytes on every build,
wherever it is built. For a `.cu` source, `please_cuda` gives nvcc
`-frandom-seed=0x<hash>`, a 32-bit FNV-1a hash of the source's path and the
arguments its scan recorded, and
`-Xcudafe --orig_src_path_name=<the source's path>`, so cudafe++ names the
module and each anonymous namespace from neither the source's absolute path,
its mtime nor its own process id. In that path every character but letters,
digits and `_ . / + -` is written `%XX`, since nvcc splits the option at a space
or a comma. clang gets the same hash as `-cuid=<hash>`, which it would otherwise
make from the source's absolute path. After nvcc, `please_cuda` zeroes the
process id it writes into its temporary file's name, in the object's file symbol
and in the name of the function that runs the file's dynamic initialisers. Debug
information (`-g`, `-G`) records the directories a compile ran in, so a `.cu`
object built with it differs from one build directory to another. With
`-lineinfo` or `-G`, `ptxas` also writes the modification time and size of each
source file it finds into the line table; a `cubin` action has no source, so
there they are 0. In a `.cpp` object the directory reads `/proc/self/cwd`, the
`PWD` the compiler is given.

A mirror also holds every file that is byte for byte the same as a header the
source includes. gcc leaves out of the list of headers it read a
`#pragma once` header that is a copy of one it already read, and the compile
still has to find it.

### Remote execution

With Please's remote execution on, every action but the run of a `cuda_test` can
run on a server of the Remote Execution API. The rules set one platform
property, `slots`: a number that says how much of a worker an action needs.
Compiling a large kernel takes gigabytes of memory, so a worker that runs as many
compiles as it has cores can run out.

- **A server that schedules by `slots`** runs, on each worker, only as many
  actions as their `slots` fit. A compile asks for the library's
  `compile_slots`, and a device link or a program link for `CompileSlots`. The
  `cubin` and `host` steps need far less, and ask for 1.
- **Another server** may ignore a property it does not know, and then `slots` does
  nothing: limit how many actions a worker runs some other way. If it instead
  runs an action only on workers that declare its properties, declare `slots` on
  yours.

A local build ignores `slots`; `plz -n` limits how many actions it runs at once.

To choose a value, measure the peak memory of the library's largest compile, over
the whole process tree and not `nvcc` alone, divide it by a worker's memory per
slot, and round up. The `cicc` step is what takes the most. As a guide, with CUDA
13.2 the largest kernels of the public FlashAttention package take `cicc` about
6 GiB, and `ptxas` and the host compile under 1 GiB each.

## `cuda_device_link`

Links the device code of `cuda_library` targets built with `rdc` into one
object, `<name>.o`, with `nvcc -dlink`. With clang it checks that the code
links, and the object holds nothing (below).

| Argument | Meaning |
| -- | -- |
| `deps` | The `cuda_library` targets, all with `dlto` or all without: a mix, or no `rdc` library at all, fails the build. With `dlto` the device link runs with `-dlto`. |
| `archs` | The GPU generations, each `sm_NN`, that `deps` were compiled for, instead of `Archs`. |
| `device_compiler`, `host_compiler` | The [compilers](#compilers), instead of `DeviceCompiler` and `HostCompiler`. `deps` compiled by another device compiler fail the build. |
| `libs` | Device libraries the kernels call, such as `libnvshmem_device.a`, each one file, in the order to link them. A `cuda_binary`, `torch_extension` or `python_extension` with this target among its `deps` links them too; any other consumer adds them to its own link, because the device-linked object refers to the host code beside the device code it took from them. |

The object holds the linked device image and the code that registers it, not
the host code of `deps`. So a consumer lists the device link beside the
libraries it links:

```c++
// device_link/scale.cu
__device__ float scale(float x) { return 2.0f * x; }
```

```c++
// device_link/apply.cu
// Defined in scale.cu.
extern __device__ float scale(float);

__global__ void apply(float* x, int n) {
  int i = blockIdx.x * blockDim.x + threadIdx.x;
  if (i < n) {
    x[i] = scale(x[i]);
  }
}

int launch_apply(float* x, int n) {
  apply<<<(n + 255) / 256, 256>>>(x, n);
  return cudaGetLastError();
}
```

```c++
// device_link/main.cpp
#include <cuda_runtime.h>

#include <cstdio>

int launch_apply(float* x, int n);

int main() {
  float host = 21.0f;
  float* device = nullptr;
  if (cudaMalloc(&device, sizeof host) != cudaSuccess ||
      cudaMemcpy(device, &host, sizeof host, cudaMemcpyHostToDevice) != cudaSuccess ||
      launch_apply(device, 1) != cudaSuccess ||
      cudaMemcpy(&host, device, sizeof host, cudaMemcpyDeviceToHost) != cudaSuccess) {
    std::fprintf(stderr, "%s\n", cudaGetErrorString(cudaGetLastError()));
    return 1;
  }
  std::printf("%g\n", host);  // 42
  return 0;
}
```

```python
# device_link/BUILD
subinclude("///cuda//build_defs:cuda")

cuda_library(
    name = "kernels",
    srcs = [
        "apply.cu",
        "scale.cu",
    ],
    rdc = True,
)

cuda_device_link(
    name = "device_link",
    deps = [":kernels"],
)

cuda_binary(
    name = "double",
    srcs = [],
    main = "main.cpp",
    deps = [
        ":device_link",
        ":kernels",
    ],
)
```

Without `:device_link`, `__cudaRegisterLinkedBinary_…` is undefined: a binary
fails to link, and a shared object linked without `--no-undefined` fails when
it is loaded.

clang device-links relocatable objects while it links their host code, and has no
object that holds the device image alone. So with `clang` as the device
compiler, `cuda_device_link` runs that link once and throws its output away, for
an undefined device symbol to fail there, and `<name>.o` is empty. The consumer
is written the same way, but its link must be clang's, with these flags, or it
silently holds no device code:

```
--offload-new-driver -fgpu-rdc --cuda-path=<toolkit> --offload-arch=<each arch>
```

and `-foffload-lto` for libraries built with `dlto`. `cuda_binary`,
`torch_extension` and `python_extension` add them, and the `libs`, themselves.
clang reads neither nvcc's relocatable objects nor device libraries that nvcc
made.

## `cuda_binary`

A CUDA program from `.cu` and `.cpp` files, compiled as `cuda_library` compiles
them and linked into one executable. This one uses the `vector_add` library
[above](#cuda_library):

```c++
// program/main.cu
#include <cstdio>

#include "vector_add.h"

int main() {
  constexpr int kCount = 1000;
  float* a = nullptr;
  float* sum = nullptr;
  cudaMalloc(&a, kCount * sizeof(float));
  cudaMalloc(&sum, kCount * sizeof(float));
  cudaMemset(a, 0, kCount * sizeof(float));

  int error = vector_add(a, a, sum, kCount);
  float last = -1.0f;
  if (error == cudaSuccess) {
    error = cudaMemcpy(&last, sum + kCount - 1, sizeof last, cudaMemcpyDeviceToHost);
  }
  if (error != cudaSuccess || last != 0.0f) {
    std::fprintf(stderr, "%s, %g\n", vector_add_error(error), last);
    return 1;
  }
  std::puts("ok");
  return 0;
}
```

```python
# program/BUILD
subinclude("///cuda//build_defs:cuda")

cuda_binary(
    name = "program",
    srcs = [],
    main = "main.cu",
    deps = ["//vector_add"],
)

cuda_test(
    name = "program_test",
    srcs = [],
    main = "main.cu",
    deps = ["//vector_add"],
)
```

| Argument | Meaning |
| -- | -- |
| `srcs`, `main` | The sources, and the `.cu` or `.cpp` file that holds `int main()`. |
| `deps` | The `cuda_library` targets to link in, with the `cuda_device_link` of those built with `rdc`, and the [C++ libraries](#c-libraries-and-programs) and other targets whose code, headers, defines and `cc:ld:` linker flags the sources need. |
| `rdc`, `dlto` | As for `cuda_library`. With `rdc` the program's own device link is part of it, over its sources and every `rdc` library among its `deps`. It takes no device libraries: kernels that call one go in a `cuda_library`, with a `cuda_device_link` that has them as `libs`, and the program leaves `rdc` out. |
| `hdrs`, `includes`, `defines`, `cuda_flags`, `cxx_flags`, `archs`, `compile_slots` | As for `cuda_library`. |
| `device_compiler`, `host_compiler` | The [compilers](#compilers), instead of `DeviceCompiler` and `HostCompiler`: for the sources, the device link, and the link, which is the host compiler's. `deps` built with `rdc` by another device compiler fail the build. |
| `labels` | Labels of the program. |

It builds with no GPU, remotely like any other target. The CUDA runtime is
linked in (`libcudart_static.a`), as `nvcc` does by default, so
`plz run //program` needs only a Linux amd64 machine with a GPU of a generation in
`archs` and NVIDIA's driver. A program whose linker flags name another CUDA
library, such as `-lcublas`, needs that library where it runs too.

## `cuda_test`

A `cuda_binary` that is run as a test, and passes when it exits 0, such as
`program_test` [above](#cuda_binary). It takes the same arguments but
`test_only`, and `timeout`, in seconds (600 by default).

Every `cuda_test` carries the label `gpu`, because it runs on the machine that
runs `plz test`. A machine with no GPU builds it as it builds anything else, and
leaves its run out:

```sh
plz test --exclude gpu //...     # on a machine with no GPU
plz test //program:program_test  # on a machine with one
```

Only the run is local: with remote execution on, the program is still compiled
and linked remotely. The test runs outside Please's test sandbox, with the
toolkit's libraries on `LD_LIBRARY_PATH`, before what `LD_LIBRARY_PATH`
already holds. Set it to the directory of the driver's `libcuda.so.1` when the
loader does not search there.

A program that finds no GPU, or one of a generation it was not built for,
should say so and exit 1, as those in `test/cuda_test` and `test/device_link`
do, so the test never passes without having run a kernel.

## C++ libraries and programs

cc-rules' targets and these depend on each other in both directions, by `deps`
alone. They need cc-rules, as the plugin `cc`:

```python
# plugins/BUILD, continued
plugin_repo(
    name = "cc",
    plugin = "cc-rules",
    revision = "v0.7.3",
)
```

```ini
; .plzconfig, continued
[Plugin "cc"]
Target = //plugins:cc
```

Include directories carry across in both directions. Defines do not: since its
v0.7.1, cc-rules gives a target's `defines` to that target alone. A define that
both sides need is set on both.

`test/cc_interop` builds a larger form of both examples below with every pair of
[compilers](#compilers), and runs the programs: their host code needs no GPU.

### A C++ library in a CUDA program

A `cuda_binary`, `cuda_test`, `torch_extension` or `python_extension` links
every `cc_library` among its `deps`, and the libraries those depend on, also
when only a `cuda_library` names them:

```c++
// interop/base.h
#pragma once

int base();
```

```c++
// interop/base.cpp
#include "base.h"

int base() { return 40; }
```

```c++
// interop/offset.h
#pragma once

int offset(int value);
```

```c++
// interop/offset.cpp
#include "offset.h"

#include "base.h"

int offset(int value) { return base() + value; }
```

```c++
// interop/kernels.h
#pragma once

int offset_on_host(int value);

// Adds offset(value) to each of data's elements, on the GPU.
void add_offset(int* data, int size, int value);
```

```c++
// interop/kernels.cu
#include "kernels.h"
#include "offset.h"

__global__ void add_offset_kernel(int* data, int size, int by) {
  int i = blockIdx.x * blockDim.x + threadIdx.x;
  if (i < size) {
    data[i] += by;
  }
}

int offset_on_host(int value) { return offset(value); }

void add_offset(int* data, int size, int value) {
  add_offset_kernel<<<(size + 255) / 256, 256>>>(data, size, offset(value));
}
```

```c++
// interop/main.cpp
#include <cstdio>

#include "kernels.h"

int main() {
  std::printf("%d\n", offset_on_host(2));  // 42
  return 0;
}
```

```python
# interop/BUILD
subinclude(
    "///cc//build_defs:cc",
    "///cuda//build_defs:cuda",
)

cc_library(
    name = "base",
    srcs = ["base.cpp"],
    hdrs = ["base.h"],
    includes = ["."],
)

cc_library(
    name = "offset",
    srcs = ["offset.cpp"],
    hdrs = ["offset.h"],
    includes = ["."],
    deps = [":base"],
)

cuda_library(
    name = "kernels",
    srcs = ["kernels.cu"],  # calls a function of offset.h
    hdrs = ["kernels.h"],
    deps = [":offset"],
)

cuda_binary(
    name = "program",
    srcs = [],
    main = "main.cpp",
    deps = [":kernels"],
)
```

Only what the program refers to is taken from a library, unless the library
sets `alwayslink`, which links all of it. The order of `deps` does not matter.

- A library's `linker_flags` are used, but the link searches the pinned
  compiler's own libraries and the toolkit's, not the machine's: `-lz` fails
  unless another flag, `-L<directory>`, says where a dependency put it.
- `pkg_config_libs` and `pkg_config_cflags` are ignored.
- A `cc_shared_object` is not linked.

### A CUDA library in a C++ program

A `cc_binary`, `cc_test` or `cc_shared_object` lists the `cuda_library`, and
beside it `///cuda//toolkit:cudart_static`, the CUDA runtime of the configured
`Toolkit` with the system libraries it needs:

```python
# interop/BUILD, continued
cc_binary(
    name = "cc_program",
    srcs = ["main.cpp"],
    deps = [
        ":kernels",
        "///cuda//toolkit:cudart_static",
    ],
)
```

The program needs no CUDA toolkit where it runs, only the driver. A
`cuda_library` does not bring the runtime itself, since a torch extension
links the shared one; without it the link of a program fails with
`undefined reference to __cudaRegisterFatBinary`.

- A library built with `rdc` by nvcc needs its
  [`cuda_device_link`](#cuda_device_link) in the same `deps`.
- One built with `rdc` by clang needs the flags given there, and the clang that
  compiled it as the linker, which a `cc_*` rule does not arrange: use
  `cuda_binary`.
- A `cc_shared_object` holds a runtime of its own. A program that links the
  runtime too has two, each knowing only the kernels linked with it.

### Two C++ compilers

A `cc_library` is compiled, and a `cc_binary` linked, by the cc plugin's
compiler: `CppTool`, by default the machine's `c++`. A `cuda_library` is
compiled, and a `cuda_binary` linked, by `HostCompiler`. Both use one C++ ABI
when both use libstdc++, but the side that links must have a C++ and a C
library at least as new as the other side was compiled with. When it does not,
the link fails:

| The link says | Cause |
| -- | -- |
| an undefined reference to a `std::` or `__cxxabiv1::` name, or one ending `@GLIBCXX_…` | The other side was compiled by a newer gcc. |
| an undefined reference to a C function, such as `__isoc23_strtol` | The other side was compiled against a newer glibc. |
| an undefined reference to a `std::__1::` name | One side uses LLVM's libc++, which never links with libstdc++. |

One compiler for both removes the difference:

```ini
[Plugin "cc"]
CppTool = ///cuda//compilers:gcc|g++
```

## Torch extensions

Three rules build what torch's `CUDAExtension` and `BuildExtension` build, with
every kernel an action of its own. torch and CPython are targets of yours; here
they are the pinned wheel and a pinned build:

```python
# third_party/torch/BUILD
subinclude("///cuda//build_defs:cuda")

genrule(
    name = "torch_wheel",
    timeout = 1200,
    outs = ["torch-2.13.0+cu130.whl"],
    cmd = 'curl -fsSL --retry 5 -o "$OUT" "https://download-r2.pytorch.org/whl/cu130/torch-2.13.0%2Bcu130-cp313-cp313-manylinux_2_28_x86_64.whl"',
    hashes = ["95bdbad2f0786bd448932e4b72a6404aa22290db6ec954e24edfa6d33c833c8f"],
)

genrule(
    name = "torch",
    timeout = 1200,
    srcs = [":torch_wheel"],
    outs = ["torch"],
    cmd = '"$TOOLS_ARCAT" x "$SRCS" -o "$OUT"',
    tools = {"arcat": [CONFIG.ARCAT_TOOL]},
)

genrule(
    name = "python_archive",
    outs = ["cpython-3.13.14.tar.gz"],
    cmd = 'curl -fsSL --retry 5 -o "$OUT" "https://github.com/astral-sh/python-build-standalone/releases/download/20260805/cpython-3.13.14%2B20260805-x86_64-unknown-linux-gnu-install_only_stripped.tar.gz"',
    hashes = ["39e82d05926bdcd206732026bcd878d9f00e288cd227d91c1fabf379b6ea4fa5"],
)

genrule(
    name = "python",
    srcs = [":python_archive"],
    outs = ["python"],
    binary = True,
    cmd = 'mkdir "$OUT" && tar -xzf "$SRCS" -C "$OUT" --strip-components=1',
    entry_points = {"python3": "python/bin/python3.13"},
    visibility = ["PUBLIC"],
)

torch_headers(
    name = "torch_headers",
    python = ":python|python3",
    torch = ":torch",
    visibility = ["PUBLIC"],
)
```

```c++
// extension/twice.h
#pragma once

#include <ATen/ATen.h>

at::Tensor twice(const at::Tensor& x);
```

```c++
// extension/twice.cu
#include "twice.h"

#include <c10/cuda/CUDAGuard.h>
#include <c10/cuda/CUDAStream.h>

__global__ void twice_kernel(const float* x, float* out, int64_t n) {
  int64_t i = static_cast<int64_t>(blockIdx.x) * blockDim.x + threadIdx.x;
  if (i < n) {
    out[i] = 2.0f * x[i];
  }
}

at::Tensor twice(const at::Tensor& x) {
  TORCH_CHECK(x.is_cuda() && x.scalar_type() == at::kFloat, "twice: a float32 tensor on a GPU");
  c10::cuda::CUDAGuard guard(x.device());
  cudaStream_t stream = c10::cuda::getCurrentCUDAStream();
  at::Tensor in = x.contiguous();
  at::Tensor out = at::empty_like(in);
  unsigned int blocks = (in.numel() + 255) / 256;
  if (blocks > 0) {
    twice_kernel<<<blocks, 256, 0, stream>>>(in.const_data_ptr<float>(), out.mutable_data_ptr<float>(), in.numel());
  }
  return out;
}
```

```c++
// extension/binding.cpp
#include <torch/extension.h>

#include "twice.h"

PYBIND11_MODULE(TORCH_EXTENSION_NAME, m) { m.def("twice", &twice); }
```

```python
# extension/twice/__init__.py
import torch  # loads the libraries the extension is linked against

from twice_ext import twice
```

```python
# extension/BUILD
subinclude("///cuda//build_defs:cuda")

cuda_library(
    name = "kernels",
    srcs = ["twice.cu"],
    hdrs = ["twice.h"],
    deps = ["//third_party/torch:torch_headers"],
)

torch_extension(
    name = "twice_ext",
    srcs = ["binding.cpp"],
    deps = [":kernels"],
)

python_extension_package(
    name = "twice",
    srcs = ["twice/__init__.py"],
    distribution = "twice",
    extensions = [":twice_ext"],
    requires = ["torch"],
    version = "0.1.0",
)
```

Extensions are built for CPython on Linux x86_64.

### `torch_headers`

The torch and the CPython that extensions are built for.

| Argument | Meaning |
| -- | -- |
| `torch` | An unpacked torch wheel: a directory holding `torch/include` and `torch/lib`. |
| `python` | The interpreter of the CPython, such as `":python|python3"`. The build runs it, to ask where its headers are, so they must be installed with it. |

The output is a directory holding copies of torch's headers, of the six
libraries torch's `cpp_extension` links, and of CPython's headers. A target
with this among its deps, or its deps' deps, gets from its labels what
`cpp_extension` passes: the include directories, `TORCH_API_INCLUDE_EXTENSION_H`,
the libraries, and, for `.cu` sources, the four `__CUDA_NO_*` defines and, with
nvcc, `--expt-relaxed-constexpr`. A target's `cuda_flags` come after these, so
`-U__CUDA_NO_HALF_OPERATORS__` there undoes that define.

`python` has no default, because an extension loads only into the CPython it is
built for. With [python-rules](https://github.com/please-build/python-rules),
give it the interpreter your `python_binary` targets run with. Debian's and
Ubuntu's own python will not do with the plugin's compilers: its `pyconfig.h`
includes another, which is with the system's headers and not its own.

### `torch_extension`

| Argument | Meaning |
| -- | -- |
| `srcs` | The binding: the sources that call `PYBIND11_MODULE(TORCH_EXTENSION_NAME, m)`. `TORCH_EXTENSION_NAME` is the last part of the module's name. |
| `deps` | The `cuda_library` targets to link in, with a `torch_headers` among them or their deps, the `cuda_device_link` of those built with `rdc`, and any [C++ libraries](#c-libraries-and-programs). |
| `module` | The module's name as Python imports it, `name` by default. `twice._C` is a [module of the package `twice`](#a-module-inside-a-package). Only the binding is compiled with it. |
| `runpath` | Directories the module's libraries are looked for in when it is loaded. `$ORIGIN` is the directory its own file is in: torch's libraries are in `$ORIGIN/torch/lib` for a module `_C`, and in `$ORIGIN/../torch/lib` for `twice._C`. None by default: a module imported after `import torch` finds torch's libraries and CUDA's runtime already loaded. |
| `cuda_flags`, `cxx_flags` | Flags for the binding, as for `cuda_library`. |
| `device_compiler`, `host_compiler` | The [compilers](#compilers), instead of `DeviceCompiler` and `HostCompiler`: for the binding, and the link, which is the host compiler's. `deps` built with `rdc` by another device compiler fail the build. |
| `repo` | The [`cuda_repo`](#cuda_repo) the binding is part of: `srcs` are then paths in it, or patterns. |

The output is a directory, `<name>.ext`, holding one file,
`<module>.cpython-313-x86_64-linux-gnu.so` for CPython 3.13, or
`twice/_C.cpython-313-x86_64-linux-gnu.so` for `twice._C`. The link fails if
that file does not define `PyInit_<last part of the name>`, which is a binding
that did not use `TORCH_EXTENSION_NAME`.

A library of the toolkit that the code calls beyond the CUDA runtime, such as
nvrtc, is a dep that carries the linker's flag for it:

```python
filegroup(
    name = "nvrtc",
    labels = ["cc:ld:-lnvrtc"],
)
```

### `python_extension_package`

| Argument | Meaning |
| -- | -- |
| `distribution`, `version` | The distribution, as `pip` knows it. File names have the name in lower case, with each run of `-`, `_` and `.` one `_`. |
| `srcs` | The package's sources, and any other file it installs, at their paths in the Please package. |
| `extensions` | The `torch_extension` and `python_extension` targets, all for one CPython. Each is installed where its module's name says: `twice_ext` at the top level, `twice._C` in `twice/`. |
| `requires` | The distributions it needs, one `Requires-Dist` each. |

| Output | What |
| -- | -- |
| `:<name>` | The directory `<name>.installed`: the package as an installer leaves it in `site-packages`, `.dist-info` included. Put it on `PYTHONPATH`, or in an image. |
| `:<name>_whl` | The directory `<name>.dist`, holding the same tree as a wheel, such as `twice-0.1.0-cp313-cp313-linux_x86_64.whl`. |

A `python_library` or `python_binary` lists `:<name>` in its `deps`. The
`.pex` then holds the package, and is unpacked to run. torch itself comes from
the caller, by `PYTHONPATH` or as another dep.

### A module inside a package

`flash_mla.cuda`, `deep_gemm._C`: a module whose name has dots is installed
inside the package. The example above, with its module as `twice._C`, differs in
two files, and its binding is the same one:

```python
# extension/twice/__init__.py
import torch  # loads the libraries the extension is linked against

from twice._C import twice
```

```python
# extension/BUILD, the torch_extension
torch_extension(
    name = "twice_ext",
    srcs = ["binding.cpp"],
    module = "twice._C",
    deps = [":kernels"],
)
```

## Python extensions without torch

`python_extension` builds a module as `torch_extension` does, against CPython's
headers alone. The headers of a binding library are a dep of yours, which says
where they are with a `cc:inc:` label. This one uses pybind11, and the CPython
of the [torch example](#torch-extensions):

```python
# third_party/pybind11/BUILD
subinclude("///cuda//build_defs:cuda")

genrule(
    name = "pybind11_wheel",
    outs = ["pybind11.whl"],
    cmd = 'curl -fsSL --retry 5 -o "$OUT" "https://files.pythonhosted.org/packages/33/fd/8762f7ee3e4e4be6d1d846cffb4916dd9bb02b2f800d3603718a0efe494c/pybind11-3.1.0-py3-none-any.whl"',
    hashes = ["b8488090f8acffbcb6b5d6a85571a6827a0a2981ffb75e5a0b27b87c4a6b7dd0"],
)

genrule(
    name = "pybind11",
    srcs = [":pybind11_wheel"],
    outs = ["pybind11"],
    cmd = '"$TOOLS_ARCAT" x "$SRCS" -o "$OUT"',
    labels = ["cc:inc:third_party/pybind11/pybind11/pybind11/include"],
    tools = {"arcat": [CONFIG.ARCAT_TOOL]},
    visibility = ["PUBLIC"],
)

python_headers(
    name = "python_headers",
    python = "//third_party/torch:python|python3",
    visibility = ["PUBLIC"],
)
```

```c++
// index/helpers.cpp
#include <pybind11/pybind11.h>

static long total(const pybind11::iterable& sizes) {
  long sum = 0;
  for (pybind11::handle size : sizes) {
    sum += size.cast<long>();
  }
  return sum;
}

PYBIND11_MODULE(helpers_cpp, m) { m.def("total", &total); }
```

```python
# index/index/__init__.py
from index.datasets.helpers_cpp import total
```

```python
# index/BUILD
subinclude("///cuda//build_defs:cuda")

python_extension(
    name = "helpers",
    srcs = ["helpers.cpp"],
    module = "index.datasets.helpers_cpp",
    deps = [
        "//third_party/pybind11",
        "//third_party/pybind11:python_headers",
    ],
)

python_extension_package(
    name = "index",
    srcs = ["index/__init__.py"],
    distribution = "index",
    extensions = [":helpers"],
    version = "0.1.0",
)
```

### `python_headers`

The CPython that extensions are built for, when there is no
[`torch_headers`](#torch_headers), which brings CPython's headers itself.

| Argument | Meaning |
| -- | -- |
| `python` | The interpreter of the CPython, such as `":python|python3"`. The build runs it, to ask where its headers are, so they must be installed with it. See [`torch_headers`](#torch_headers). |

The output is a directory holding a copy of those headers. A `cuda_library` or
a `cc_library` with this among its deps, or its deps' deps, compiles against
them too.

### `python_extension`

Its arguments are [`torch_extension`](#torch_extension)'s, and so is its output,
but:

- One of `deps`, or of their deps, is a `python_headers`.
- The binding names its module itself, by the last part of `module`:
  `PYBIND11_MODULE(helpers_cpp, m)` for `index.datasets.helpers_cpp`.
  `TORCH_EXTENSION_NAME` is not defined.
- A module that does not call CUDA needs none where it is imported. One that
  does, as every one with a kernel does, needs `libcudart.so`, by `runpath` or
  `LD_LIBRARY_PATH`. With `///cuda//toolkit:cudart_static` among its `deps` it
  needs the driver alone, and holds a runtime of its own.

## `cuda_repo`

A third-party Python package, fetched and built from its source. This is
causal-conv1d, with the `torch_headers` of the [torch example](#torch-extensions):

```python
# third_party/cuda/BUILD
subinclude("///cuda//build_defs:cuda")

cuda_repo(
    name = "causal_conv1d",
    extensions = [":causal_conv1d_cuda"],
    git_repo = "Dao-AILab/causal-conv1d",
    git_revision = "v1.7.0",
    hashes = ["708bacd4fb4ef6cad3999c9360e2a0f9521f556748a745b60f746b275db73c09"],
    requires = ["torch"],
    version = "1.7.0",
)

cuda_library(
    name = "causal_conv1d_kernels",
    srcs = ["csrc/*.cu"],
    hdrs = ["csrc/*.h"],
    cuda_flags = [
        "-U__CUDA_NO_HALF_OPERATORS__",
        "-U__CUDA_NO_HALF_CONVERSIONS__",
        "-U__CUDA_NO_BFLOAT16_OPERATORS__",
        "-U__CUDA_NO_BFLOAT16_CONVERSIONS__",
        "--expt-relaxed-constexpr",
        "--expt-extended-lambda",
        "--use_fast_math",
    ],
    includes = ["csrc"],
    repo = ":causal_conv1d",
    deps = ["//third_party/torch:torch_headers"],
)

torch_extension(
    name = "causal_conv1d_cuda",
    srcs = ["csrc/causal_conv1d.cpp"],
    repo = ":causal_conv1d",
    deps = [":causal_conv1d_kernels"],
)
```

`//third_party/cuda:causal_conv1d` is the package, with the outputs of a
[`python_extension_package`](#python_extension_package), its wheel
`//third_party/cuda:causal_conv1d_whl` among them.

A target with `repo` takes its sources from inside the download, by path or by
pattern, and is otherwise a target like any other: each source is an action of
its own, and `cuda_device_link` and cc-rules' `cc_shared_object` take it among
their `deps`.

`go_repo` and `rust_repo` also write the targets that compile the source, from
its `go.mod` or `Cargo.toml`. A `setup.py` says what to compile only by being
run, which no rule here does, so these targets are written by hand.

The package has the label `cuda_repo:<name>@<git_revision>`, or its `version` in
place of the revision when it is given `download`. Another rule can read it with
`get_labels` in a `pre_build`, to check what the package is pinned at.

| Argument | Meaning |
| -- | -- |
| `git_repo`, `git_revision`, `hashes` | The source: a GitHub repository, as `owner/name`, the whole hash of a commit or a tag, and the sha256 of the archive GitHub makes of it. |
| `subdir` | The directory of the repository the package is built from, when it is not the top. |
| `download` | Instead of those, a target that is the source, as one directory: a [`cuda_repo_download`](#cuda_repo_download), or a `remote_file` with `extract` and `out` for a source that is not on GitHub. |
| `srcs`, `exclude` | The Python sources, and any other file installed at its path in the source: paths or patterns, and what the patterns leave out. `<name>/**/*.py` by default. |
| `extensions` | The `torch_extension` and `python_extension` targets the package holds. |
| `data` | Targets whose files the package holds too, at their paths in the BUILD file's own package: a [`cuda_repo_files`](#cuda_repo_files), a `genrule`, a `cc_shared_object`. |
| `distribution`, `version`, `requires` | As for [`python_extension_package`](#python_extension_package). `distribution` is `name` by default. |

### `cuda_repo_download`

Source alone, for a `repo` or a `download` to name. A git submodule, which
GitHub's archives leave out, is one:

```python
# third_party/cuda/BUILD, continued
cuda_repo_download(
    name = "fmt_source",
    git_repo = "fmtlib/fmt",
    git_revision = "553ec11ec06fbe0beebfbb45f9dc3c9eabd83d28",
    hashes = ["c314292789d28c3c3b420e75a7b2d1706f685f7fb63289128d46aeaea2c6be71"],
)

cuda_library(
    name = "fmt",
    srcs = [],
    hdrs = ["include/**"],
    includes = ["include"],
    repo = ":fmt_source",
)
```

Its arguments are `cuda_repo`'s: `git_repo`, `git_revision`, `hashes` and
`subdir`.

### `cuda_repo_files`

Files of a `cuda_repo`, as a target: for its `data`, when the package holds them
at another path than the source does, or for a `genrule` to read.

```python
# third_party/cuda/BUILD, continued
cuda_repo_files(
    name = "causal_conv1d_headers",
    srcs = ["*.h"],
    prefix = "causal_conv1d/include",
    repo = ":causal_conv1d",
    subdir = "csrc",
)
```

With `data = [":causal_conv1d_headers"]`, the package holds the headers of
`csrc` in `causal_conv1d/include`.

| Argument | Meaning |
| -- | -- |
| `srcs`, `exclude` | Paths in `subdir`, or patterns, and what the patterns leave out. |
| `subdir` | The directory of `repo` they are in. The whole of it by default. |
| `prefix` | The directory to put them in. |

## `cuda_toolkit`

`cuda_toolkit` downloads each component's archive, pinned by sha256, and
unpacks them into one directory, without static libraries (`*_static.a`)
except `cuda_cudart`'s, which holds `libcudart_static.a`. A component's own
`LICENSE`, `LICENSE.txt` and `README` are in `share/licenses/<component>/`.

`Toolkit` is the plugin's own, `//toolkit:toolkit`, unless you name another. It
holds the compiler, the runtime and the math libraries (`libcublas`,
`libcufft`, `libcurand`, `libcusolver`, `libcusparse`), which are most of its
2.0 GB. This one is an 80 MB download, and builds every nvcc example on this
page. A source that includes a header of another component needs that component
too, every `.cu` that clang compiles needs `libcurand`, and
[`cudart_static`](#a-cuda-library-in-a-c-program) needs `cuda_cudart`:

```python
# third_party/cuda/BUILD
subinclude(
    "///cuda//build_defs:cuda",
    "///cuda//toolkit/redist:13.2.1",
)

cuda_toolkit(
    name = "toolkit",
    components = [
        "cuda_nvcc",
        "cuda_cccl",
        "cuda_crt",
        "cuda_cudart",
        "libnvvm",
    ],
    redist = CUDA_REDIST,
    version = "13.2.1",
)
```

```ini
[Plugin "cuda"]
Toolkit = //third_party/cuda:toolkit
```

A toolkit can also hold a single component, one that `Toolkit` need not have,
or the libraries that go beside a program where it runs. This makes a target of
each, such as `//third_party/cuda:libcublas`:

```python
# third_party/cuda/BUILD, continued
for component in [
    "cuda_cupti",
    "libcublas",
    "libnvjitlink",
]:
    cuda_toolkit(
        name = component,
        components = [component],
        redist = CUDA_REDIST,
        version = "13.2.1",
    )
```

| Argument | Meaning |
| -- | -- |
| `version` | The CUDA version, which must be `redist`'s. |
| `components` | The components, by their names in NVIDIA's manifest. |
| `redist` | The pinned manifest: `CUDA_REDIST`, from a `toolkit/redist/<version>.build_defs`. |

The pins are `toolkit/redist/<version>.build_defs`, generated from NVIDIA's
`redistrib_<version>.json`, never edited by hand. To add a version to this
repository, download
`https://developer.download.nvidia.com/compute/cuda/redist/redistrib_<version>.json`,
then run:

```sh
./pleasew run //tools/please_cuda -- manifest \
  --json $PWD/redistrib_<version>.json \
  --out $PWD/toolkit/redist/<version>.build_defs
```

then add `<version>` to `toolkit/redist/BUILD`.

## What is not supported

- **Windows**, to build on or to build for.
- **ARM.** The toolkit, the gcc and the clang are NVIDIA's, Bootlin's and
  LLVM's x86-64 Linux builds, and what they compile is for x86-64 Linux.
  `please_cuda` is released for ARM, but the plugin pins no ARM toolkit for it to
  run.
- **Several CUDA versions in one build.** `CudaVersion` and `Toolkit` are the
  plugin's settings, one for every target of the repository.
- **Python extensions for anything but CPython on Linux x86_64**, or for its
  stable ABI (`abi3`): each is for the one CPython it is built against.
- **Compiler pairs** other than the three [above](#compilers), and what clang
  cannot compile of CUDA 13.2, listed there.

## Developing

```sh
./pleasew test --exclude gpu //...
```

runs every test that needs no GPU: `please_cuda`'s own (`tools/please_cuda`),
and the rules' (`test/`), which check what the compilers wrote: the objects,
the GPU generations in them, that two builds are the same bytes, and that what
they link into loads. It downloads about 5 GB and needs Linux amd64; a Mac runs
`//tools/...`. In this repository `PleaseCudaTool` is built from source
(`.plzconfig`), so the tests run the code beside them. CI runs both for every
pull request, and also

```sh
./pleasew --profile sanitize test -c dbg //tools/...
./pleasew test --exclude gpu -o plugin.cuda.pleasecudatool://package:please_cuda_linux_amd64 //test/...
```

the tool's tests under AddressSanitizer and UndefinedBehaviorSanitizer, and the
rules' with the binary that is released.

## Releasing

Two things are released, each when its version changes on `main`:

- **please_cuda**, tagged `please-cuda-v<version>`: `tools/please_cuda/VERSION`
  and `tools/please_cuda/ChangeLog`. `//package:please_cuda_release_files`
  cross-compiles it with a pinned zig for every released platform: Linux
  binaries that are static, with musl, and macOS ones that link `libSystem`
  alone. Every Linux host builds the same bytes, and releases are built on
  Linux. That is why `tools/release.build_defs` can pin the release in the same
  change that makes it, and why `//package:release_hashes_test` fails as soon
  as `please_cuda` changes without being re-pinned. To change the tool: bump
  its version, there and in `tools/release.build_defs`, run
  `./pleasew build //package:please_cuda_release_files`, and write the four new
  hashes (`shasum -a 256 plz-out/bin/package/*`) into
  `tools/release.build_defs`.
- **The plugin**, tagged `v<version>`: `VERSION` and `ChangeLog`.

`release.yaml` builds the tool on CI, refuses to publish a binary whose hash
isn't the pinned one, and publishes the tool before the plugin that pins it.

## Licence

Apache 2.0; see `LICENSE`. That covers this repository, not what the rules
download: CUDA is under NVIDIA's own licence.
