subinclude(
    "///cc//build_defs:cc",
    "//build_defs:cuda",
)

# C++ libraries in CUDA programs, and CUDA libraries in C++ programs. Nothing
# here needs a GPU.

_PKG = package_name()

cc_library(
    name = "base",
    srcs = [
        "announce.cpp",
        "base.cpp",
    ],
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

# Nothing refers to either of these. A program holds the first, because it sets
# alwayslink, and not the second.
cc_library(
    name = "plugin",
    srcs = ["plugin.cpp"],
    deps = [":base"],
    alwayslink = True,
)

cc_library(
    name = "unreferenced",
    srcs = ["unreferenced.cpp"],
    deps = [":base"],
)

# The pairs of compilers test/compilers has: a prefix for the pair's targets,
# the device compiler and the host compiler. The first is the plugin's default.
_PAIRS = [
    ("", "nvcc", "//compilers:gcc|g++"),
    ("nvcc_clang_", "nvcc", "//compilers:clang|clang++"),
    ("clang_clang_", "clang", "//compilers:clang|clang++"),
]

for pair, device_compiler, host_compiler in _PAIRS:
    for infix, rdc in [
        ("", False),
        ("rdc_", True),
    ]:
        cuda_library(
            name = f"{pair}{infix}kernels",
            srcs = ["kernels.cu"],
            hdrs = ["kernels.h"],
            device_compiler = device_compiler,
            host_compiler = host_compiler,
            rdc = rdc,
            deps = [":offset"],
        )

    cuda_device_link(
        name = f"{pair}device_link",
        device_compiler = device_compiler,
        host_compiler = host_compiler,
        deps = [f":{pair}rdc_kernels"],
    )

    # The C++ libraries, direct dependencies of the program.
    cuda_binary(
        name = f"{pair}direct_program",
        srcs = ["kernels.cu"],
        hdrs = ["kernels.h"],
        device_compiler = device_compiler,
        host_compiler = host_compiler,
        main = "main.cpp",
        deps = [
            ":offset",
            ":plugin",
            ":unreferenced",
        ],
    )

    # :offset and :base only by way of the cuda_library.
    cuda_binary(
        name = f"{pair}program",
        srcs = [],
        device_compiler = device_compiler,
        host_compiler = host_compiler,
        main = "main.cpp",
        deps = [
            ":plugin",
            ":unreferenced",
            f":{pair}kernels",
        ],
    )

    # The cuda_library only by way of a cc_library, its device code linked by
    # the program.
    cc_library(
        name = f"{pair}plugin_over_kernels",
        srcs = ["plugin.cpp"],
        deps = [
            ":base",
            f":{pair}rdc_kernels",
        ],
        alwayslink = True,
    )

    cuda_binary(
        name = f"{pair}rdc_program",
        srcs = [],
        device_compiler = device_compiler,
        host_compiler = host_compiler,
        main = "main.cpp",
        rdc = True,
        deps = [
            ":unreferenced",
            f":{pair}plugin_over_kernels",
        ],
    )

    # The extension links the shared runtime, whatever a dependency brings for
    # a C++ program.
    torch_extension(
        name = f"{pair}extension",
        srcs = ["binding.cpp"],
        device_compiler = device_compiler,
        host_compiler = host_compiler,
        module = "offset_ext",
        deps = [
            f":{pair}kernels",
            "//test/torch_extension:torch_headers",
            "//toolkit:cudart_static",
        ],
    )

    # The other way: a C++ program and a C++ shared object of the cuda_library.
    # The tests read their symbols, which cc-rules strips by default.
    cc_binary(
        name = f"{pair}cc_program",
        srcs = ["main.cpp"],
        deps = [
            ":plugin",
            f":{pair}kernels",
            "//toolkit:cudart_static",
        ],
        strip = False,
    )

    cc_shared_object(
        name = f"{pair}cc_shared",
        deps = [
            f":{pair}kernels",
            "//toolkit:cudart_static",
        ],
        strip = False,
    )

    # A C++ program links nvcc's relocatable device code by the device link.
    # clang's needs flags that no cc_binary gives (see the README).
    cc_programs = [f"{pair}cc_program"]
    if device_compiler == "nvcc":
        cc_programs += [f"{pair}cc_rdc_program"]
        cc_binary(
            name = f"{pair}cc_rdc_program",
            srcs = ["main.cpp"],
            deps = [
                ":plugin",
                f":{pair}device_link",
                f":{pair}rdc_kernels",
                "//toolkit:cudart_static",
            ],
            strip = False,
        )

    if CONFIG.HOSTOS == "linux" and CONFIG.HOSTARCH == "amd64":
        # Each program runs its host code, holds one device image and the
        # runtime, and has only what it needs of the C++ libraries.
        for program in [
            f"{pair}direct_program",
            f"{pair}program",
            f"{pair}rdc_program",
        ] + cc_programs:
            gentest(
                name = f"{program}_test",
                data = {
                    "program": [f":{program}"],
                    "toolkit": [CONFIG.CUDA.TOOLKIT],
                },
                no_test_output = True,
                test_cmd = " && ".join([
                    "$DATA_PROGRAM",
                    "nm -C $DATA_PROGRAM > symbols",
                    "grep ' T offset(int)$' symbols",
                    "grep ' T base()$' symbols",
                    "grep ' plugin_order$' symbols",
                    "! grep unreferenced_order symbols",
                    "readelf -d $DATA_PROGRAM > dynamic",
                    "grep -q NEEDED dynamic",
                    "! grep libcudart dynamic",
                    "$DATA_TOOLKIT/bin/cuobjdump --list-elf $DATA_PROGRAM > elf",
                    "cat elf",
                    "test $(grep -c '^ELF file' elf) -eq 1",
                    "grep -q '^ELF file.*sm_90' elf",
                ]),
            )

        # It loads with no GPU driver, every symbol resolved.
        gentest(
            name = f"{pair}cc_shared_test",
            data = {
                "dlopen_check": ["//test/vector_add:dlopen_check"],
                "shared": [f":{pair}cc_shared"],
                "toolkit": [CONFIG.CUDA.TOOLKIT],
            },
            no_test_output = True,
            test_cmd = " && ".join([
                "$DATA_DLOPEN_CHECK ./$DATA_SHARED",
                "nm -C $DATA_SHARED > symbols",
                "grep ' T add_offset(int\\*, int, int)$' symbols",
                "grep ' T offset(int)$' symbols",
                "readelf -d $DATA_SHARED > dynamic",
                "grep -q NEEDED dynamic",
                "! grep libcudart dynamic",
                "$DATA_TOOLKIT/bin/cuobjdump --list-elf $DATA_SHARED > elf",
                "grep '^ELF file.*sm_90' elf",
            ]),
        )

        gentest(
            name = f"{pair}extension_test",
            data = [f":{pair}extension"],
            no_test_output = True,
            test_cmd = " && ".join([
                "extension=$DATA/offset_ext.cpython-313-x86_64-linux-gnu.so",
                "nm -C $extension > symbols",
                "grep ' T offset(int)$' symbols",
                "grep ' T base()$' symbols",
                "! grep ' U offset(int)$' symbols",
                "grep ' U __cudaRegisterFatBinary' symbols",
                "readelf -d $extension | grep 'NEEDED.*libcudart'",
            ]),
        )
