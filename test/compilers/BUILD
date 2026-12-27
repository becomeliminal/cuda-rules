subinclude("//build_defs:cuda")

# The plugin's test packages, built once with each pair of compilers it
# supports. README.md has the table.

_PKG = package_name()

_VECTOR_ADD = "//test/vector_add"

_DEVICE_LINK = "//test/device_link"

_TORCH_EXTENSION = "//test/torch_extension"

# python_extension_package installs a source at its path in this package.
genrule(
    name = "vector_add_init",
    srcs = [f"{_TORCH_EXTENSION}:sources|__init__.py"],
    outs = ["vector_add/__init__.py"],
    cmd = 'mkdir -p "$(dirname "$OUT")" && cp "$SRCS" "$OUT"',
)

# Each pair: the device compiler, the target of the host compiler, its entry
# point, and the program that entry point is.
_PAIRS = [
    ("nvcc_gcc", "nvcc", "//compilers:gcc", "g++", "bin/x86_64-buildroot-linux-gnu-g++"),
    ("nvcc_clang", "nvcc", "//compilers:clang", "clang++", "bin/clang++"),
    ("clang_clang", "clang", "//compilers:clang", "clang++", "bin/clang++"),
]

_SRCS = [
    "kernel_a.cu",
    "kernel_b.cu",
    "host.cpp",
]

_RDC_SRCS = [
    "apply.cu",
    "scale.cu",
]

def _objects(library, srcs):
    return " ".join([f"{_PKG}/{library}.objs/{src}.o" for src in srcs])

# Links objects into a shared object with nothing undefined, by the pair's host
# compiler, loads it with no GPU driver, and lists its device images in elf.
def _link_and_load(program, objects):
    return [
        f"$DATA_HOST/{program} -shared -Wl,--build-id=none -Wl,--no-undefined -o libtest.so {objects} -L$DATA_TOOLKIT/lib -lcudart",
        "LD_LIBRARY_PATH=$DATA_TOOLKIT/lib $DATA_DLOPEN_CHECK ./libtest.so",
        "$DATA_TOOLKIT/bin/cuobjdump --list-elf libtest.so > elf",
        "cat elf",
    ]

for pair, device_compiler, host_target, entry_point, program in _PAIRS:
    host_compiler = f"{host_target}|{entry_point}"

    for suffix in [
        "",
        "_again",
    ]:
        cuda_library(
            name = f"{pair}_kernels{suffix}",
            srcs = [f"{_VECTOR_ADD}:sources|{src}" for src in _SRCS],
            device_compiler = device_compiler,
            host_compiler = host_compiler,
            deps = [
                f"{_VECTOR_ADD}:api",
                f"{_VECTOR_ADD}:headers",
            ],
        )

    # Two builds of the same sources give the same objects.
    gentest(
        name = f"{pair}_determinism_test",
        data = [
            f":{pair}_kernels",
            f":{pair}_kernels_again",
        ],
        no_test_output = True,
        test_cmd = " && ".join([
            f"cmp {_PKG}/{pair}_kernels.objs/{src}.o {_PKG}/{pair}_kernels_again.objs/{src}.o"
            for src in _SRCS
        ]),
    )

    # A kernel that calls a device function of another source, device-linked.
    cuda_library(
        name = f"{pair}_rdc_kernels",
        srcs = [f"{_DEVICE_LINK}:sources|{src}" for src in _RDC_SRCS],
        device_compiler = device_compiler,
        host_compiler = host_compiler,
        rdc = True,
        deps = [f"{_DEVICE_LINK}:api"],
    )

    cuda_device_link(
        name = f"{pair}_device_link",
        device_compiler = device_compiler,
        host_compiler = host_compiler,
        deps = [f":{pair}_rdc_kernels"],
    )

    # The same kernels in a program, whose link is clang's device link for
    # clang. Running it needs a GPU; building it does not.
    cuda_binary(
        name = f"{pair}_program",
        srcs = [f"{_DEVICE_LINK}:sources|{src}" for src in _RDC_SRCS],
        device_compiler = device_compiler,
        host_compiler = host_compiler,
        main = f"{_DEVICE_LINK}:sources|gpu_test_main.cpp",
        rdc = True,
        deps = [f"{_DEVICE_LINK}:api"],
    )

    # Its device image is the same linked in another package: nvlink writes the
    # directories it searches into the image, and an action's directory must not
    # show in them.
    gentest(
        name = f"{pair}_directory_test",
        data = {
            "deeper": [f"//test/compilers/deeper:{pair}_program"],
            "program": [f":{pair}_program"],
            "toolkit": [CONFIG.CUDA.TOOLKIT],
        },
        no_test_output = True,
        test_cmd = " && ".join([
            'top="$PWD"',
            "mkdir here deeper",
            '(cd here && "$top/$DATA_TOOLKIT/bin/cuobjdump" --extract-elf all "$top/$DATA_PROGRAM")',
            '(cd deeper && "$top/$DATA_TOOLKIT/bin/cuobjdump" --extract-elf all "$top/$DATA_DEEPER")',
            "test $(ls here | wc -l) -eq 1",
            "diff -r here deeper",
        ]),
    )

    # The kernel alone, and the device function it calls in a device library
    # that the device link has as libs, in a program that links both. A space
    # in the library's path must not split it.
    cuda_library(
        name = f"{pair}_function",
        srcs = [f"{_DEVICE_LINK}:sources|scale.cu"],
        device_compiler = device_compiler,
        host_compiler = host_compiler,
        rdc = True,
        deps = [f"{_DEVICE_LINK}:api"],
    )

    genrule(
        name = f"{pair}_device_library",
        srcs = [f":{pair}_function"],
        outs = [f"{pair} device library/libdevice.a"],
        cmd = 'mkdir -p "$(dirname "$OUT")" && "$TOOLS/bin/x86_64-buildroot-linux-gnu-ar" rcsD "$OUT" ' + _objects(f"{pair}_function", ["scale.cu"]),
        tools = ["//compilers:gcc"],
    )

    cuda_library(
        name = f"{pair}_caller",
        srcs = [f"{_DEVICE_LINK}:sources|apply.cu"],
        device_compiler = device_compiler,
        host_compiler = host_compiler,
        rdc = True,
        deps = [f"{_DEVICE_LINK}:api"],
    )

    cuda_device_link(
        name = f"{pair}_library_device_link",
        device_compiler = device_compiler,
        host_compiler = host_compiler,
        libs = [f":{pair}_device_library"],
        deps = [f":{pair}_caller"],
    )

    cuda_binary(
        name = f"{pair}_library_program",
        srcs = [],
        device_compiler = device_compiler,
        host_compiler = host_compiler,
        main = f"{_DEVICE_LINK}:sources|gpu_test_main.cpp",
        deps = [
            f":{pair}_caller",
            f":{pair}_library_device_link",
        ],
    )

    for linked in [
        "program",
        "library_program",
    ]:
        gentest(
            name = f"{pair}_{linked}_test",
            data = {
                "program": [f":{pair}_{linked}"],
                "toolkit": [CONFIG.CUDA.TOOLKIT],
            },
            no_test_output = True,
            test_cmd = " && ".join([
                "$DATA_TOOLKIT/bin/cuobjdump --list-elf $DATA_PROGRAM > elf",
                "cat elf",
                "test $(grep -c '^ELF file' elf) -eq 1",
                "grep -q '^ELF file.*sm_90' elf",
            ]),
        )

    cuda_library(
        name = f"{pair}_torch_kernels",
        srcs = [f"{_TORCH_EXTENSION}:sources|vector_add_kernel.cu"],
        device_compiler = device_compiler,
        host_compiler = host_compiler,
        deps = [
            f"{_TORCH_EXTENSION}:headers",
            f"{_TORCH_EXTENSION}:torch_headers",
        ],
    )

    # It also holds the relocatable kernels, whose device code its link takes
    # from the device link (nvcc) or links itself (clang). The link fails
    # unless the module defines PyInit_vector_add_ext.
    torch_extension(
        name = f"{pair}_torch_extension",
        srcs = [f"{_TORCH_EXTENSION}:sources|binding.cpp"],
        device_compiler = device_compiler,
        host_compiler = host_compiler,
        module = "vector_add_ext",
        deps = [
            f":{pair}_device_link",
            f":{pair}_rdc_kernels",
            f":{pair}_torch_kernels",
        ],
    )

    # One device image for the torch kernel, and one for the relocatable
    # kernels linked together.
    gentest(
        name = f"{pair}_torch_extension_test",
        data = {
            "extension": [f":{pair}_torch_extension"],
            "toolkit": [CONFIG.CUDA.TOOLKIT],
        },
        no_test_output = True,
        test_cmd = " && ".join([
            "$DATA_TOOLKIT/bin/cuobjdump --list-elf $DATA_EXTENSION/vector_add_ext.cpython-313-x86_64-linux-gnu.so > elf",
            "cat elf",
            "test $(grep -c '^ELF file.*sm_90' elf) -eq 2",
            "test $(grep -c '^ELF file' elf) -eq 2",
        ]),
    )

    python_extension_package(
        name = f"{pair}_torch_package",
        srcs = [":vector_add_init"],
        distribution = "vector_add",
        extensions = [f":{pair}_torch_extension"],
        requires = ["torch"],
        version = "0.1.0",
    )

    if CONFIG.HOSTOS == "linux" and CONFIG.HOSTARCH == "amd64":
        gentest(
            name = f"{pair}_load_test",
            data = {
                "dlopen_check": [f"{_VECTOR_ADD}:dlopen_check"],
                "host": [host_target],
                "kernels": [f":{pair}_kernels"],
                "toolkit": [CONFIG.CUDA.TOOLKIT],
            },
            no_test_output = True,
            test_cmd = " && ".join(_link_and_load(program, _objects(f"{pair}_kernels", _SRCS)) + [
                "grep -q sm_90 elf",
                "! grep -v sm_90 elf",
            ]),
        )

        # clang links the device code in this link, given the flags that
        # torch_extension gives its own.
        device_flags = " --offload-new-driver -fgpu-rdc --cuda-path=$DATA_TOOLKIT --offload-arch=sm_90" if device_compiler == "clang" else ""

        gentest(
            name = f"{pair}_device_link_test",
            data = {
                "device_link": [f":{pair}_device_link"],
                "dlopen_check": [f"{_VECTOR_ADD}:dlopen_check"],
                "host": [host_target],
                "kernels": [f":{pair}_rdc_kernels"],
                "toolkit": [CONFIG.CUDA.TOOLKIT],
            },
            no_test_output = True,
            test_cmd = " && ".join(_link_and_load(program, _objects(f"{pair}_rdc_kernels", _RDC_SRCS) + " $DATA_DEVICE_LINK" + device_flags) + [
                "test $(grep -c '^ELF file' elf) -eq 1",
                "grep -q '^ELF file.*sm_90' elf",
            ]),
        )
