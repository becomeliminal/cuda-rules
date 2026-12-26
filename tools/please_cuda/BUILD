subinclude(
    "///cc//build_defs:c",
    "//tools:release",
)

_SANITIZER_FLAGS = PLEASE_CUDA_CFLAGS + [
    "-fsanitize=address,undefined",
    "-fno-omit-frame-pointer",
    "-fno-sanitize-recover=all",
]

_LIB_SRCS = [
    "compile.c",
    "cubin.c",
    "dlink.c",
    "dryrun.c",
    "elf.c",
    "host.c",
    "json.c",
    "link.c",
    "manifest.c",
    "package.c",
    "ptx.c",
    "python.c",
    "sandbox.c",
    "scan.c",
    "sha256.c",
    "toolchain.c",
]

_LIB_HDRS = [
    "dryrun.h",
    "please_cuda.h",
]

c_library(
    name = "please_cuda_lib",
    srcs = _LIB_SRCS,
    hdrs = _LIB_HDRS,
    compiler_flags = PLEASE_CUDA_CFLAGS,
)

# What the release builds in //package compile: the sources and their headers.
filegroup(
    name = "srcs",
    srcs = {
        "c": ["main.c"] + _LIB_SRCS,
        "h": _LIB_HDRS,
    },
    visibility = ["//package/..."],
)

# The plugin's tool. This repository's own PleaseCudaTool points here
# (.plzconfig), so its tests run this source; a user's defaults to the released
# build of it, //tools:please_cuda, pinned by sha256.
c_binary(
    name = "please_cuda",
    srcs = ["main.c"],
    compiler_flags = PLEASE_CUDA_CFLAGS,
    visibility = ["PUBLIC"],
    deps = [":please_cuda_lib"],
)

# Each test's data files, which it reads as $DATA_<NAME>.
_TEST_DATA = {
    "scan": {
        "fake_compiler": ["testdata/fake_compiler.sh"],
        "fixture": ["testdata/tmpxft.o"],
    },
    "compile": {
        "fake_compiler": ["testdata/fake_compiler.sh"],
        "fixture": ["testdata/tmpxft.o"],
    },
    "dlink": {
        "fake_compiler": ["testdata/fake_compiler.sh"],
        "fixture": ["testdata/tmpxft.o"],
    },
    "dryrun": {
        "sm80_sm90": ["testdata/dryrun_sm80_sm90.txt"],
        "sm90": ["testdata/dryrun_sm90.txt"],
    },
    "elf": {
        "fixture": ["testdata/tmpxft.o"],
    },
    "link": {
        "fake_compiler": ["testdata/fake_compiler.sh"],
        "fixture": ["testdata/extension.so"],
        "patchlevel": ["testdata/patchlevel.h"],
    },
    "manifest": {
        "fixture_json": ["testdata/redistrib_fixture.json"],
    },
    "package": {
        "metadata": ["testdata/package/METADATA"],
        "record": ["testdata/package/RECORD"],
        "top_level": ["testdata/package/top_level.txt"],
        "wheel": ["testdata/package/WHEEL"],
    },
    "sha256": {},
}

# split_test runs the toolkit's own nvcc, which is Linux amd64 only.
if CONFIG.HOSTOS == "linux" and CONFIG.HOSTARCH == "amd64":
    _TEST_DATA["split"] = {
        "clang": ["//compilers:clang"],
        "gcc": ["//compilers:gcc"],
        "header": ["//test/nvcc_split:add_header"],
        "source": ["//test/nvcc_split:add_source"],
        "toolkit": ["//toolkit:toolkit"],
    }

for test, data in sorted(_TEST_DATA.items()):
    c_test(
        name = f"{test}_test",
        srcs = [
            "test_support.c",
            f"{test}_test.c",
        ],
        hdrs = ["test_support.h"],
        compiler_flags = PLEASE_CUDA_CFLAGS,
        data = data,
        deps = [":please_cuda_lib"],
    )

# The same tests under AddressSanitizer and UndefinedBehaviorSanitizer, which
# need gcc's libasan and libubsan: Linux amd64 only.
if CONFIG.HOSTOS == "linux" and CONFIG.HOSTARCH == "amd64":
    c_library(
        name = "please_cuda_lib_sanitized",
        srcs = _LIB_SRCS,
        hdrs = _LIB_HDRS,
        compiler_flags = _SANITIZER_FLAGS,
        test_only = True,
    )

    for test, data in sorted(_TEST_DATA.items()):
        c_test(
            name = f"{test}_sanitized_test",
            srcs = [
                "test_support.c",
                f"{test}_test.c",
            ],
            hdrs = ["test_support.h"],
            compiler_flags = _SANITIZER_FLAGS,
            data = data,
            linker_flags = [
                "-lasan",
                "-lubsan",
            ],
            deps = [":please_cuda_lib_sanitized"],
        )

# The committed manifest is exactly what please_cuda writes from NVIDIA's
# redistrib_13.2.1.json. Regenerate it with:
#   ./pleasew run //tools/please_cuda -- manifest \
#     --json $PWD/tools/please_cuda/testdata/redistrib_13.2.1.json \
#     --out $PWD/toolkit/redist/13.2.1.build_defs
gentest(
    name = "redist_13_2_1_test",
    data = {
        "please_cuda": [":please_cuda"],
        "json": ["testdata/redistrib_13.2.1.json"],
        "manifest": ["//toolkit/redist:13.2.1"],
    },
    no_test_output = True,
    test_cmd = " && ".join([
        "$DATA_PLEASE_CUDA manifest --json $DATA_JSON --out generated.build_defs",
        "diff -u $DATA_MANIFEST generated.build_defs",
    ]),
)
