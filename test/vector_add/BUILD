subinclude(
    "//build_defs:cuda",
    "///cc//build_defs:c",
    "///cc//build_defs:cc",
)

_PKG = package_name()

_SRCS = [
    "kernel_a.cu",
    "kernel_b.cu",
    "host.cpp",
]

# Sources that define no external non-weak symbol. Without the seed
# please_cuda gives nvcc, cudafe++ names the module of each from the source's
# mtime and its own process id.
_INTERNAL_SRCS = [
    "anonymous_only.cu",
    "instantiation_only.cu",
    "initialiser_only.cu",
]

cc_library(
    name = "api",
    hdrs = ["include/vector_add.h"],
    includes = ["include"],
    visibility = ["PUBLIC"],
)

# The library's sources, each by its name, and its header, for test/compilers to
# build with every pair of compilers.
filegroup(
    name = "sources",
    srcs = {file: [file] for file in _SRCS},
    visibility = ["PUBLIC"],
)

filegroup(
    name = "headers",
    srcs = ["common.h"],
    visibility = ["PUBLIC"],
)

cuda_library(
    name = "kernels",
    srcs = _SRCS,
    hdrs = ["common.h"],
    deps = [":api"],
)

# The same library again, so its objects are built by a second, independent
# set of actions.
cuda_library(
    name = "kernels_again",
    srcs = _SRCS,
    hdrs = ["common.h"],
    deps = [":api"],
)

cuda_library(
    name = "internal",
    srcs = _INTERNAL_SRCS,
)

# Two sources whose names differ only in a character a target name cannot
# hold as it is.
cuda_library(
    name = "similar_names",
    srcs = [
        "similar/a-b.cu",
        "similar/a_b.cu",
    ],
)

# A source in a directory whose name holds a space: nvcc splits some of its
# options' values at one.
genrule(
    name = "spaced",
    srcs = ["anonymous_only.cu"],
    outs = {"spaced.cu": ["with space/spaced.cu"]},
    cmd = 'mkdir -p "$(dirname "$OUT")" && cp "$SRCS" "$OUT"',
)

cuda_library(
    name = "spaced_kernels",
    srcs = [":spaced|spaced.cu"],
)

# Two libraries of kernel_a.cu that differ only in a header nothing includes.
filegroup(
    name = "unused_v1",
    srcs = ["v1/unused.h"],
)

filegroup(
    name = "unused_v2",
    srcs = ["v2/unused.h"],
)

cuda_library(
    name = "probe_v1",
    srcs = ["kernel_a.cu"],
    hdrs = ["common.h"],
    deps = [
        ":api",
        ":unused_v1",
    ],
)

cuda_library(
    name = "probe_v2",
    srcs = ["kernel_a.cu"],
    hdrs = ["common.h"],
    deps = [
        ":api",
        ":unused_v2",
    ],
)

# One object per source, at its package-relative path, and nothing else.
gentest(
    name = "objects_test",
    data = [":kernels"],
    no_test_output = True,
    test_cmd = " && ".join([
        f'for f in $DATA; do echo "${{f#{_PKG}/}}"; done | LC_ALL=C sort > objects',
        "printf '%s\\n' kernels.objs/host.cpp.o kernels.objs/kernel_a.cu.o kernels.objs/kernel_b.cu.o > want",
        "diff -u want objects",
    ]),
)

gentest(
    name = "spaced_test",
    data = {
        "objects": [":spaced_kernels"],
        "toolkit": [CONFIG.CUDA.TOOLKIT],
    },
    no_test_output = True,
    test_cmd = f"$DATA_TOOLKIT/bin/cuobjdump --list-elf {_PKG}/spaced_kernels.objs/spaced.cu.o | grep sm_90",
)

# Each .cu object holds sm_90 machine code and nothing else, and no PTX.
gentest(
    name = "arch_test",
    data = {
        "objects": [":kernels"],
        "toolkit": [CONFIG.CUDA.TOOLKIT],
    },
    no_test_output = True,
    test_cmd = " && ".join([
        "checked=0",
        "for f in $DATA_OBJECTS; do case \"$f\" in *.cu.o) ;; *) continue ;; esac; " +
        "$DATA_TOOLKIT/bin/cuobjdump --list-elf \"$f\" > elf || exit 1; " +
        "grep -q sm_90 elf || { echo \"$f: no sm_90 machine code\" >&2; cat elf >&2; exit 1; }; " +
        "if grep -v sm_90 elf; then echo \"$f: machine code for another generation\" >&2; exit 1; fi; " +
        "$DATA_TOOLKIT/bin/cuobjdump --list-ptx \"$f\" > ptx 2>&1 || true; " +
        "if grep '\\.ptx' ptx; then echo \"$f: holds PTX\" >&2; exit 1; fi; " +
        "checked=$((checked + 1)); done",
        "test $checked -eq 2",
    ]),
)

# A header the source does not include reaches neither its mirror nor its
# compile.
gentest(
    name = "header_test",
    data = {
        "mirror_v1": [":_probe_v1#scan_kernel_a.cu"],
        "mirror_v2": [":_probe_v2#scan_kernel_a.cu"],
        "probe_v1": [":probe_v1"],
        "probe_v2": [":probe_v2"],
    },
    no_test_output = True,
    test_cmd = " && ".join([
        "diff -r $DATA_MIRROR_V1 $DATA_MIRROR_V2",
        "if find $DATA_MIRROR_V1 $DATA_MIRROR_V2 -name unused.h | grep .; then exit 1; fi",
        f"cmp {_PKG}/probe_v1.objs/kernel_a.cu.o {_PKG}/probe_v2.objs/kernel_a.cu.o",
    ]),
)

# A compile takes the library's compile_slots, or the plugin's CompileSlots
# without one; of nvcc's steps, ptx takes them, and a cubin and a host take 1.
# A scan takes no slots of its own. get_labels gives a target's labels with
# those of what it depends on, so a cubin's are its own and its ptx's.
cuda_library(
    name = "slots",
    srcs = ["kernel_a.cu"],
    hdrs = ["common.h"],
    compile_slots = 7,
    deps = [":api"],
)

cuda_library(
    name = "slots_host",
    srcs = ["host.cpp"],
    hdrs = ["common.h"],
    compile_slots = 7,
    deps = [":api"],
)

def _write_slots(name):
    set_command(name, "echo '" + " ".join(get_labels(name, "remote-platform-property:slots=")) + "' > $OUT")

for target, file in {
    ":_kernels#ptx_kernel_a.cu": "slots_default",
    ":_slots#ptx_kernel_a.cu": "slots_override",
    ":slots_host": "slots_host_override",
    ":_slots#cubin_sm_90_kernel_a.cu": "slots_cubin",
    ":_slots#scan_kernel_a.cu": "slots_scan",
}.items():
    genrule(
        name = file,
        outs = [file + ".txt"],
        cmd = "false",
        pre_build = _write_slots,
        deps = [target],
    )

gentest(
    name = "slots_test",
    data = [
        ":slots_cubin",
        ":slots_default",
        ":slots_host_override",
        ":slots_override",
        ":slots_scan",
    ],
    no_test_output = True,
    test_cmd = " && ".join([
        f"test \"$(cat {_PKG}/slots_default.txt)\" = {CONFIG.CUDA.COMPILE_SLOTS}",
        f"test \"$(cat {_PKG}/slots_override.txt)\" = 7",
        f"test \"$(cat {_PKG}/slots_host_override.txt)\" = 7",
        f"test \"$(cat {_PKG}/slots_cubin.txt)\" = '1 7'",
        f"test -z \"$(cat {_PKG}/slots_scan.txt)\"",
    ]),
)

# Each source has its own scan and compile, and its own object.
gentest(
    name = "similar_names_test",
    data = [":similar_names"],
    no_test_output = True,
    test_cmd = " && ".join([
        f"test -f {_PKG}/similar_names.objs/similar/a-b.cu.o",
        f"test -f {_PKG}/similar_names.objs/similar/a_b.cu.o",
        f"! cmp -s {_PKG}/similar_names.objs/similar/a-b.cu.o {_PKG}/similar_names.objs/similar/a_b.cu.o",
    ]),
)

# The plugin's default host compiler, inside //compilers:gcc.
_HOST = "bin/x86_64-buildroot-linux-gnu-g++"

# The flags cuda_library gives a scan for a target with no includes, defines or
# deps, so a scan run by hand records the same arguments.
_SCAN_FLAGS = " ".join(
    [f"--arch {arch}" for arch in CONFIG.CUDA.ARCHS] + [
        f"--default-cuda-flags '{CONFIG.CUDA.DEFAULT_CUDA_FLAGS}'",
        f"--default-cxx-flags '{CONFIG.CUDA.DEFAULT_CXX_FLAGS}'",
    ],
)

_COMPILERS = f'--toolkit "$toolkit" --device-compiler nvcc --host-compiler "$host/{_HOST}" --host-root "$host"'

# Builds src as cuda_library does, but in the directory dir with the source's
# mtime set to mtime, then compares the object with :internal's.
def _rebuild(src, dir, mtime):
    return " && ".join([
        f"mkdir -p {dir}/{_PKG}",
        f"cp {_PKG}/{src} {dir}/{_PKG}/{src}",
        f"touch -t {mtime} {dir}/{_PKG}/{src}",
        f'(cd {dir} && "$please_cuda" scan {_COMPILERS} --src {_PKG}/{src} --out {src}.mirror {_SCAN_FLAGS} && ' +
        f'"$please_cuda" compile {_COMPILERS} --mirror {src}.mirror --src {_PKG}/{src} --out {src}.o --time {src}.time.csv)',
        f"cmp {dir}/{src}.o {_PKG}/internal.objs/{src}.o",
    ])

# Two builds of the same sources give the same objects: :kernels and
# :kernels_again, and :internal's sources built twice more, each in another
# directory with another mtime.
gentest(
    name = "determinism_test",
    data = {
        "host": ["//compilers:gcc"],
        "please_cuda": [CONFIG.CUDA.PLEASE_CUDA_TOOL],
        "toolkit": [CONFIG.CUDA.TOOLKIT],
        "srcs": _INTERNAL_SRCS,
        "kernels": [
            ":kernels",
            ":kernels_again",
        ],
        "internal": [":internal"],
    },
    no_test_output = True,
    test_cmd = " && ".join(
        [
            f"cmp {_PKG}/kernels.objs/{src}.o {_PKG}/kernels_again.objs/{src}.o"
            for src in _SRCS
        ] + [
            'please_cuda="$(cd "$(dirname "$DATA_PLEASE_CUDA")" && pwd -P)/$(basename "$DATA_PLEASE_CUDA")"',
            'toolkit="$(cd "$DATA_TOOLKIT" && pwd -P)"',
            'host="$(cd "$DATA_HOST" && pwd -P)"',
        ] + [
            _rebuild(src, "first", "200001010000") + " && " + _rebuild(src, "second", "201506150930")
            for src in _INTERNAL_SRCS
        ],
    ),
)

# No compiler, and nothing CUDA, comes from the machine. please_cuda scans
# and compiles kernel_b.cu as :kernels does, with CUDA variables pointing
# nowhere and nothing at all on PATH, and writes the same object.
_HERMETIC_ENV = " ".join([
    "CUDA_HOME=/nonexistent",
    "CUDA_PATH=/nonexistent",
    "NVCC_PREPEND_FLAGS=--bogus",
    "NVCC_APPEND_FLAGS=--bogus",
    "CPATH=/nonexistent",
    "PATH=/nonexistent",
])

_HERMETIC_COMPILERS = f"--toolkit $DATA_TOOLKIT --device-compiler nvcc --host-compiler $DATA_HOST/{_HOST} --host-root $DATA_HOST"

_HERMETIC_SCAN_FLAGS = f"--isystem {_PKG}/include " + _SCAN_FLAGS

gentest(
    name = "hermetic_test",
    data = {
        "host": ["//compilers:gcc"],
        "please_cuda": [CONFIG.CUDA.PLEASE_CUDA_TOOL],
        "toolkit": [CONFIG.CUDA.TOOLKIT],
        "srcs": [
            "kernel_b.cu",
            "include/vector_add.h",
        ],
        "kernels": [":kernels"],
    },
    no_test_output = True,
    test_cmd = " && ".join([
        f"if env {_HERMETIC_ENV} /bin/sh -c 'command -v nvcc || command -v g++'; then echo 'a compiler is on PATH' >&2; exit 1; fi",
        f"env {_HERMETIC_ENV} $DATA_PLEASE_CUDA scan {_HERMETIC_COMPILERS} --src {_PKG}/kernel_b.cu --out mirror {_HERMETIC_SCAN_FLAGS}",
        f"env {_HERMETIC_ENV} $DATA_PLEASE_CUDA compile {_HERMETIC_COMPILERS} --mirror mirror --src {_PKG}/kernel_b.cu --out kernel_b.cu.o --time kernel_b.cu.time.csv",
        f"cmp kernel_b.cu.o {_PKG}/kernels.objs/kernel_b.cu.o",
    ]),
)

# The objects link into a shared object that loads with every symbol resolved,
# with no GPU driver.
c_binary(
    name = "dlopen_check",
    srcs = ["dlopen_check.c"],
    test_only = True,
    visibility = ["PUBLIC"],
)

if CONFIG.HOSTOS == "linux" and CONFIG.HOSTARCH == "amd64":
    gentest(
        name = "load_test",
        data = {
            "dlopen_check": [":dlopen_check"],
            "host": ["//compilers:gcc"],
            "kernels": [":kernels"],
            "toolkit": [CONFIG.CUDA.TOOLKIT],
        },
        no_test_output = True,
        test_cmd = " && ".join([
            f"$DATA_HOST/{_HOST} -shared -Wl,--build-id=none -o libvector_add.so " +
            " ".join([f"{_PKG}/kernels.objs/{src}.o" for src in _SRCS]) +
            " -L$DATA_TOOLKIT/lib -lcudart",
            "LD_LIBRARY_PATH=$DATA_TOOLKIT/lib $DATA_DLOPEN_CHECK ./libvector_add.so",
        ]),
    )
