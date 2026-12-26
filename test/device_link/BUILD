subinclude(
    "//build_defs:cuda",
    "///cc//build_defs:cc",
)

_PKG = package_name()

_SRCS = [
    "scale.cu",
    "apply.cu",
]

# Sources that define no external non-weak symbol. cudafe++ would name the
# module of each from its mtime and a process id, and with rdc that name is in
# the object's symbols.
_INTERNAL_SRCS = [
    "anonymous_only.cu",
    "instantiation_only.cu",
]

cc_library(
    name = "api",
    hdrs = ["include/device_link.h"],
    includes = ["include"],
    visibility = ["PUBLIC"],
)

# The library's sources, each by its name, for test/compilers to build with
# every pair of compilers.
filegroup(
    name = "sources",
    srcs = {file: [file] for file in _SRCS + ["gpu_test_main.cpp"]},
    visibility = ["PUBLIC"],
)

# apply.cu's kernel calls a device function scale.cu defines, so each is
# compiled to relocatable device code and the two are device-linked: without
# device LTO, with it, and each of those a second time by an independent set of
# actions.
for suffix, dlto in {
    "": False,
    "_again": False,
    "_lto": True,
    "_lto_again": True,
}.items():
    cuda_library(
        name = f"kernels{suffix}",
        srcs = _SRCS,
        dlto = dlto,
        rdc = True,
        deps = [":api"],
    )

    cuda_device_link(
        name = f"device_link{suffix}",
        deps = [f":kernels{suffix}"],
    )

# instantiation_only.cu compiled in two libraries that differ only in a define,
# and device-linked together: each object's module has a name of its own.
for suffix, dlto in {
    "": False,
    "_lto": True,
}.items():
    cuda_library(
        name = f"internal{suffix}",
        srcs = _INTERNAL_SRCS,
        defines = ["SCALE_TYPE=float"],
        dlto = dlto,
        rdc = True,
    )

    cuda_library(
        name = f"internal_double{suffix}",
        srcs = ["instantiation_only.cu"],
        defines = ["SCALE_TYPE=double"],
        dlto = dlto,
        rdc = True,
    )

    cuda_device_link(
        name = f"device_link_internal{suffix}",
        deps = [
            f":internal_double{suffix}",
            f":internal{suffix}",
        ],
    )

    gentest(
        name = f"module_name{suffix}_test",
        data = [
            f":internal_double{suffix}",
            f":internal{suffix}",
        ],
        no_test_output = True,
        test_cmd = " && ".join([
            f"grep -ao '__cudaRegisterLinkedBinary_[0-9A-Za-z_]*' {_PKG}/internal{suffix}.objs/instantiation_only.cu.o | sort -u > float",
            f"grep -ao '__cudaRegisterLinkedBinary_[0-9A-Za-z_]*' {_PKG}/internal_double{suffix}.objs/instantiation_only.cu.o | sort -u > double",
            "cat float double",
            "test $(cat float | wc -l) -eq 1",
            "test $(cat double | wc -l) -eq 1",
            "! cmp -s float double",
        ]),
    )

def _objects(library, srcs):
    return " ".join([f"{_PKG}/{library}.objs/{src}.o" for src in srcs])

# The plugin's default host compiler, inside //compilers:gcc.
_HOST = "bin/x86_64-buildroot-linux-gnu-g++"

_LINK = f"$DATA_HOST/{_HOST} -shared -Wl,--build-id=none -Wl,--no-undefined -o libdevice_link.so"

# The libraries' objects and their device link make a shared object with
# nothing undefined, which loads with no GPU driver and holds one device image,
# its name matching image.
def _load_test(name, libraries, objects, device_link, image):
    gentest(
        name = name,
        data = {
            "device_link": [device_link],
            "dlopen_check": ["//test/vector_add:dlopen_check"],
            "host": ["//compilers:gcc"],
            "libraries": libraries,
            "toolkit": [CONFIG.CUDA.TOOLKIT],
        },
        no_test_output = True,
        test_cmd = " && ".join([
            f"{_LINK} {objects} $DATA_DEVICE_LINK -L$DATA_TOOLKIT/lib -lcudart",
            "LD_LIBRARY_PATH=$DATA_TOOLKIT/lib $DATA_DLOPEN_CHECK ./libdevice_link.so",
            "$DATA_TOOLKIT/bin/cuobjdump --list-elf libdevice_link.so > elf",
            "cat elf",
            "test $(grep -c '^ELF file' elf) -eq 1",
            f"grep -q '^ELF file.*{image}' elf",
        ]),
    )

if CONFIG.HOSTOS == "linux" and CONFIG.HOSTARCH == "amd64":
    for infix, suffix, image in [
        ("", "", "sm_90"),
        ("_lto", "_lto", "lto\\.sm_90\\.cubin"),
    ]:
        _load_test(
            name = f"load{infix}_test",
            device_link = f":device_link{suffix}",
            image = image,
            libraries = [f":kernels{suffix}"],
            objects = _objects(f"kernels{suffix}", _SRCS),
        )

        _load_test(
            name = f"load_internal{infix}_test",
            device_link = f":device_link_internal{suffix}",
            image = image,
            libraries = [
                f":internal{suffix}",
                f":internal_double{suffix}",
            ],
            objects = _objects(f"internal{suffix}", _INTERNAL_SRCS) + " " +
                      _objects(f"internal_double{suffix}", ["instantiation_only.cu"]),
        )

# The kernel doubles its input on a GPU: the device-linked program run.
cuda_test(
    name = "device_link_gpu_test",
    srcs = _SRCS,
    main = "gpu_test_main.cpp",
    rdc = True,
    deps = [":api"],
)

_KERNELS = _objects("kernels", _SRCS)

_KERNELS_LTO = _objects("kernels_lto", _SRCS)

# With dlto an object holds intermediate code for sm_90, and no machine code.
gentest(
    name = "lto_object_test",
    data = {
        "kernels": [":kernels_lto"],
        "toolkit": [CONFIG.CUDA.TOOLKIT],
    },
    no_test_output = True,
    test_cmd = " && ".join([
        f"for f in {_KERNELS_LTO}; do " +
        "$DATA_TOOLKIT/bin/cuobjdump --list-elf \"$f\" > elf || exit 1; " +
        "if grep '^ELF file' elf; then echo \"$f: holds machine code\" >&2; exit 1; fi; " +
        "$DATA_TOOLKIT/bin/cuobjdump -all \"$f\" > all || exit 1; " +
        "grep -q 'Fatbin nvvm code' all && grep -q 'arch = sm_90' all || { echo \"$f: no LTO code for sm_90\" >&2; cat all >&2; exit 1; }; done",
    ]),
)

# Without the device link, the same link fails: it is what defines the
# registration code each relocatable object calls.
gentest(
    name = "unresolved_test",
    data = {
        "host": ["//compilers:gcc"],
        "kernels": [":kernels"],
        "toolkit": [CONFIG.CUDA.TOOLKIT],
    },
    no_test_output = True,
    test_cmd = " && ".join([
        f"if {_LINK} {_KERNELS} -L$DATA_TOOLKIT/lib -lcudart 2> errors; then echo 'linked without the device link' >&2; exit 1; fi",
        "cat errors",
        "grep -q __cudaRegisterLinkedBinary errors",
    ]),
)

# The flags cuda_library gives the scans of :internal.
_SCAN_FLAGS = " ".join(
    [f"--arch {arch}" for arch in CONFIG.CUDA.ARCHS] + [
        "--define SCALE_TYPE=float",
        f"--default-cuda-flags '{CONFIG.CUDA.DEFAULT_CUDA_FLAGS}'",
        f"--default-cxx-flags '{CONFIG.CUDA.DEFAULT_CXX_FLAGS}'",
        "--rdc",
    ],
)

_COMPILERS = f'--toolkit "$toolkit" --device-compiler nvcc --host-compiler "$host/{_HOST}" --host-root "$host"'

# Builds src as cuda_library does, but in the directory dir with the source's
# mtime set to mtime, then compares the object with library's.
def _rebuild(library, src, flags, dir, mtime):
    return " && ".join([
        f"mkdir -p {dir}/{_PKG}",
        f"cp {_PKG}/{src} {dir}/{_PKG}/{src}",
        f"touch -t {mtime} {dir}/{_PKG}/{src}",
        f'(cd {dir} && "$please_cuda" scan {_COMPILERS} --src {_PKG}/{src} --out {src}.mirror {flags} && ' +
        f'"$please_cuda" compile {_COMPILERS} --mirror {src}.mirror --src {_PKG}/{src} --out {src}.o)',
        f"cmp {dir}/{src}.o {_PKG}/{library}.objs/{src}.o",
    ])

# Two builds of the same sources give the same objects and the same device
# link, in whichever directory each ran: the kernels and their _again twins, and
# :internal's sources built twice more, each in another directory with another
# mtime.
gentest(
    name = "determinism_test",
    data = {
        "host": ["//compilers:gcc"],
        "please_cuda": [CONFIG.CUDA.PLEASE_CUDA_TOOL],
        "toolkit": [CONFIG.CUDA.TOOLKIT],
        "srcs": _INTERNAL_SRCS,
        "built": [
            f":{target}"
            for target in [
                "kernels",
                "kernels_again",
                "kernels_lto",
                "kernels_lto_again",
                "device_link",
                "device_link_again",
                "device_link_lto",
                "device_link_lto_again",
                "internal",
                "internal_lto",
            ]
        ],
    },
    no_test_output = True,
    test_cmd = " && ".join(
        [
            f"cmp {_PKG}/kernels{mode}.objs/{src}.o {_PKG}/kernels{mode}_again.objs/{src}.o"
            for mode in [
                "",
                "_lto",
            ]
            for src in _SRCS
        ] + [
            f"cmp {_PKG}/device_link{mode}.o {_PKG}/device_link{mode}_again.o"
            for mode in [
                "",
                "_lto",
            ]
        ] + [
            'please_cuda="$(cd "$(dirname "$DATA_PLEASE_CUDA")" && pwd -P)/$(basename "$DATA_PLEASE_CUDA")"',
            'toolkit="$(cd "$DATA_TOOLKIT" && pwd -P)"',
            'host="$(cd "$DATA_HOST" && pwd -P)"',
        ] + [
            _rebuild("internal", src, _SCAN_FLAGS, "first", "200001010000") + " && " +
            _rebuild("internal", src, _SCAN_FLAGS, "second/deeper", "201506150930") + " && " +
            _rebuild(
                "internal_lto",
                src,
                _SCAN_FLAGS + " --dlto",
                "first_lto",
                "200001010000",
            ) + " && " +
            _rebuild(
                "internal_lto",
                src,
                _SCAN_FLAGS + " --dlto",
                "second_lto/deeper",
                "201506150930",
            )
            for src in _INTERNAL_SRCS
        ],
    ),
)
