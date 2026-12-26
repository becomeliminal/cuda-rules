subinclude(
    "//build_defs:cuda",
    "///cc//build_defs:cc",
)

_PKG = package_name()

_SRCS = ["saxpy.cu"]

_MAIN = "main.cpp"

cc_library(
    name = "api",
    hdrs = ["include/saxpy.h"],
    includes = ["include"],
)

# A CUDA program. It builds with no GPU, and runs on a machine with one.
cuda_binary(
    name = "saxpy",
    srcs = _SRCS,
    main = _MAIN,
    deps = [":api"],
)

# The same program as a test, which needs a GPU. Its compile_slots are for
# slots_test.
cuda_test(
    name = "saxpy_gpu_test",
    srcs = _SRCS,
    compile_slots = 2,
    main = _MAIN,
    deps = [":api"],
)

# The program holds the CUDA runtime, and does not load it from a library.
if CONFIG.HOSTOS == "linux" and CONFIG.HOSTARCH == "amd64":
    gentest(
        name = "saxpy_binary_test",
        data = [":saxpy"],
        no_test_output = True,
        test_cmd = " && ".join([
            "readelf -d $DATA > dynamic",
            "cat dynamic",
            "grep -q NEEDED dynamic",
            "if grep libcudart dynamic; then echo 'the CUDA runtime is not linked in' >&2; exit 1; fi",
            "nm $DATA > symbols",
            "grep ' [Tt] cudaLaunchKernel$' symbols",
        ]),
    )

# The compiles take the compile_slots of the cuda_test, by way of its
# cuda_binary, or the plugin's CompileSlots without one. The 1 is the cubin's
# and the host's of the .cu source.
def _write_slots(name):
    set_command(name, "echo '" + " ".join(get_labels(name, "remote-platform-property:slots=")) + "' > $OUT")

for target, file in {
    ":_saxpy#lib": "slots_default",
    ":_saxpy_gpu_test#bin_lib": "slots_override",
}.items():
    genrule(
        name = file,
        outs = [file + ".txt"],
        cmd = "false",
        pre_build = _write_slots,
        test_only = True,
        deps = [target],
    )

gentest(
    name = "slots_test",
    data = [
        ":slots_default",
        ":slots_override",
    ],
    no_test_output = True,
    test_cmd = " && ".join([
        f"test \"$(cat {_PKG}/slots_default.txt)\" = '1 {CONFIG.CUDA.COMPILE_SLOTS}'",
        f"test \"$(cat {_PKG}/slots_override.txt)\" = '1 2'",
    ]),
)
