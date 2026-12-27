subinclude("//build_defs:cuda")

# DefaultCudaFlags and DefaultCxxFlags ask for C++17, and a target's own flags
# for another standard replace it. The sources check the standard themselves, in
# every pass of a compile, so they compile only with the one they are told.

# The pairs of compilers test/compilers has.
_PAIRS = [
    ("nvcc_gcc", "nvcc", "//compilers:gcc|g++"),
    ("nvcc_clang", "nvcc", "//compilers:clang|clang++"),
    ("clang_clang", "clang", "//compilers:clang|clang++"),
]

_STANDARDS = [
    ("default", "201703L", []),
    ("cxx20", "202002L", ["-std=c++20"]),
]

_targets = []

for pair, device_compiler, host_compiler in _PAIRS:
    for standard, want, flags in _STANDARDS:
        # nvcc compiles a .cu in steps without rdc, and by one nvcc with it.
        for infix, rdc in [
            ("", False),
            ("_rdc", True),
        ]:
            _targets += [cuda_library(
                name = f"{pair}_{standard}{infix}",
                srcs = [
                    "host.cpp",
                    "kernel.cu",
                ],
                hdrs = ["standard.h"],
                cuda_flags = flags,
                cxx_flags = flags,
                defines = [f"WANT={want}"],
                device_compiler = device_compiler,
                host_compiler = host_compiler,
                rdc = rdc,
            )]

        # An extension's own source.
        _targets += [python_extension(
            name = f"{pair}_{standard}_ext",
            srcs = ["binding.cpp"],
            cxx_flags = flags,
            device_compiler = device_compiler,
            host_compiler = host_compiler,
            module = "standard",
            deps = [
                f":{pair}_{standard}",
                "//test/python_extension:python_headers",
            ],
        )]

gentest(
    name = "language_standard_test",
    data = _targets,
    no_test_output = True,
    test_cmd = "true",
)
