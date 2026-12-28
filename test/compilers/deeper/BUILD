subinclude("//build_defs:cuda")

# test/compilers' rdc program for each pair of compilers, linked from another
# directory. {pair}_directory_test there compares the two.
package(default_visibility = ["//test/compilers:all"])

_DEVICE_LINK = "//test/device_link"

for pair, device_compiler, host_compiler in [
    ("nvcc_gcc", "nvcc", "//compilers:gcc|g++"),
    ("nvcc_clang", "nvcc", "//compilers:clang|clang++"),
    ("clang_clang", "clang", "//compilers:clang|clang++"),
]:
    cuda_binary(
        name = f"{pair}_program",
        srcs = [f"{_DEVICE_LINK}:sources|{src}" for src in [
            "apply.cu",
            "scale.cu",
        ]],
        device_compiler = device_compiler,
        host_compiler = host_compiler,
        main = f"{_DEVICE_LINK}:sources|gpu_test_main.cpp",
        rdc = True,
        deps = [f"{_DEVICE_LINK}:api"],
    )
