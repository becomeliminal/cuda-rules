subinclude(
    "//build_defs:cuda",
    "///python//build_defs:python",
)

_PKG = package_name()

# torch and the CPython it is for, pinned here so that this package depends on
# nothing outside the plugin.
genrule(
    name = "_torch_wheel",
    timeout = 1200,
    outs = ["torch-2.13.0+cu130.whl"],
    cmd = 'curl -fsSL --retry 5 --retry-all-errors --retry-delay 2 -o "$OUT" "https://download-r2.pytorch.org/whl/cu130/torch-2.13.0%2Bcu130-cp313-cp313-manylinux_2_28_x86_64.whl"',
    hashes = ["95bdbad2f0786bd448932e4b72a6404aa22290db6ec954e24edfa6d33c833c8f"],
)

genrule(
    name = "_cpython_archive",
    outs = ["cpython-3.13.14.tar.gz"],
    cmd = 'curl -fsSL --retry 5 --retry-all-errors --retry-delay 2 -o "$OUT" "https://github.com/astral-sh/python-build-standalone/releases/download/20260805/cpython-3.13.14%2B20260805-x86_64-unknown-linux-gnu-install_only_stripped.tar.gz"',
    hashes = ["39e82d05926bdcd206732026bcd878d9f00e288cd227d91c1fabf379b6ea4fa5"],
)

genrule(
    name = "torch",
    timeout = 1200,
    srcs = [":_torch_wheel"],
    outs = ["torch"],
    cmd = '"$TOOLS_ARCAT" x "$SRCS" -o "$OUT"',
    tools = {"arcat": [CONFIG.ARCAT_TOOL]},
)

# The archive's top directory is python/.
genrule(
    name = "python",
    srcs = [":_cpython_archive"],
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

# The package's sources, each by its name, and its header, for test/compilers to
# build with every pair of compilers.
filegroup(
    name = "sources",
    srcs = {
        "__init__.py": ["vector_add/__init__.py"],
        "binding.cpp": ["csrc/binding.cpp"],
        "vector_add_kernel.cu": ["csrc/vector_add_kernel.cu"],
    },
    visibility = ["PUBLIC"],
)

filegroup(
    name = "headers",
    srcs = ["csrc/vector_add_kernel.h"],
    visibility = ["PUBLIC"],
)

# The package, twice: the second set shares no action with the first past the
# downloads and torch_headers, so determinism_test compares two builds.
for suffix in [
    "",
    "_again",
]:
    cuda_library(
        name = "kernels" + suffix,
        srcs = ["csrc/vector_add_kernel.cu"],
        hdrs = ["csrc/vector_add_kernel.h"],
        visibility = ["PUBLIC"],
        deps = [":torch_headers"],
    )

    torch_extension(
        name = "vector_add_ext" + suffix,
        srcs = ["csrc/binding.cpp"],
        module = "vector_add_ext",
        visibility = ["PUBLIC"],
        deps = [":kernels" + suffix],
    )

    python_extension_package(
        name = "vector_add" + suffix,
        srcs = ["vector_add/__init__.py"],
        distribution = "vector_add",
        extensions = [":vector_add_ext" + suffix],
        requires = ["torch"],
        version = "0.1.0",
        visibility = ["PUBLIC"],
    )

# A binary that imports the package. Its interpreter runs when it is built.
if CONFIG.HOSTOS == "linux" and CONFIG.HOSTARCH == "amd64":
    python_binary(
        name = "importer",
        interpreter = ":python|python3",
        main = "importer.py",
        visibility = ["PUBLIC"],
        deps = [":vector_add"],
    )

_EXTENSION = "vector_add_ext.cpython-313-x86_64-linux-gnu.so"

_WHEEL = "vector_add-0.1.0-cp313-cp313-linux_x86_64.whl"

# Two builds of the same sources give the same extension and wheel.
gentest(
    name = "determinism_test",
    data = [
        ":vector_add_again_whl",
        ":vector_add_ext",
        ":vector_add_ext_again",
        ":vector_add_whl",
    ],
    no_test_output = True,
    test_cmd = " && ".join([
        f"cmp {_PKG}/vector_add_ext.ext/{_EXTENSION} {_PKG}/vector_add_ext_again.ext/{_EXTENSION}",
        f"cmp {_PKG}/vector_add.dist/{_WHEEL} {_PKG}/vector_add_again.dist/{_WHEEL}",
    ]),
)

# The wheel is named for the CPython the extension is built for, and holds the
# package, the extension and the dist-info directory, nothing else. The CPython
# it is built for lists it.
gentest(
    name = "wheel_test",
    data = {
        "python": [":python"],
        "wheel": [":vector_add_whl"],
    },
    no_test_output = True,
    test_cmd = " && ".join([
        f'test "$(ls "$DATA_WHEEL")" = {_WHEEL}',
        '"$DATA_PYTHON/bin/python3.13" -I -c \'import sys, zipfile; print(*sorted(zipfile.ZipFile(sys.argv[1]).namelist()), sep="\\n")\' ' +
        f'"$DATA_WHEEL/{_WHEEL}" > files',
        "printf '%s\\n' vector_add-0.1.0.dist-info/METADATA vector_add-0.1.0.dist-info/RECORD " +
        "vector_add-0.1.0.dist-info/WHEEL vector_add-0.1.0.dist-info/top_level.txt " +
        f"vector_add/__init__.py {_EXTENSION} > want",
        "diff -u want files",
    ]),
)
