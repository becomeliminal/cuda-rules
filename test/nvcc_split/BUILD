subinclude("//build_defs:cuda")

_PKG = package_name()

# One source, compiled by nvcc's steps: _add#ptx_add.cu, _add#cubin_sm_90_add.cu
# and _add#host_add.cu. split_test, beside please_cuda, compiles the same source
# whole as well, and compares the objects.
cuda_library(
    name = "add",
    srcs = ["add.cu"],
    hdrs = ["add.h"],
)

filegroup(
    name = "add_source",
    srcs = ["add.cu"],
    visibility = ["PUBLIC"],
)

filegroup(
    name = "add_header",
    srcs = ["add.h"],
    visibility = ["PUBLIC"],
)

# The object links into a shared object that loads with every symbol resolved,
# with no GPU driver.
if CONFIG.HOSTOS == "linux" and CONFIG.HOSTARCH == "amd64":
    gentest(
        name = "add_loads_test",
        data = {
            "dlopen_check": ["//test/vector_add:dlopen_check"],
            "host": ["//compilers:gcc"],
            "objects": [":add"],
            "toolkit": [CONFIG.CUDA.TOOLKIT],
        },
        no_test_output = True,
        test_cmd = " && ".join([
            f"$DATA_HOST/bin/x86_64-buildroot-linux-gnu-g++ -shared -Wl,--build-id=none -o libadd.so {_PKG}/add.objs/add.cu.o -L$DATA_TOOLKIT/lib -lcudart",
            "LD_LIBRARY_PATH=$DATA_TOOLKIT/lib $DATA_DLOPEN_CHECK ./libadd.so",
        ]),
    )
