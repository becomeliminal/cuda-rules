subinclude(
    "///cc//build_defs:cc",
    "//build_defs:cuda",
    "///python//build_defs:python",
)

# Extension modules that do not use torch, in the packages their names say.

_PKG = package_name()

_TORCH_EXTENSION = "//test/torch_extension"

python_headers(
    name = "python_headers",
    python = f"{_TORCH_EXTENSION}:python|python3",
    visibility = ["PUBLIC"],
)

# The headers are the CPython's own, all of them, though it is not where it was
# built to be installed.
gentest(
    name = "python_headers_test",
    data = {
        "headers": [":python_headers"],
        "python": [f"{_TORCH_EXTENSION}:python"],
        "torch_headers": [f"{_TORCH_EXTENSION}:torch_headers"],
    },
    no_test_output = True,
    test_cmd = " && ".join([
        'test -f "$DATA_HEADERS/include/Python.h"',
        'diff -r "$DATA_PYTHON/include/python3.13" "$DATA_HEADERS/include"',
        'diff -r "$DATA_PYTHON/include/python3.13" "$DATA_TORCH_HEADERS/python/include"',
    ]),
)

# pybind11's headers, those of the torch wheel the tests already download. Its
# label is how any headers a caller unpacks reach a compile.
genrule(
    name = "pybind11",
    srcs = [f"{_TORCH_EXTENSION}:torch_headers"],
    outs = ["pybind11"],
    cmd = 'mkdir -p "$OUT/include" && cp -R "$SRCS/include/pybind11" "$OUT/include/pybind11"',
    labels = [f"cc:inc:{_PKG}/pybind11/include"],
)

# A shared library the package holds, two directories up from the extension that
# needs it, which finds it by its runpath alone.
genrule(
    name = "unit",
    srcs = {
        "hdr": ["csrc/unit.h"],
        "src": ["csrc/unit.cpp"],
    },
    outs = ["tally/lib/libtally_unit.so"],
    cmd = 'mkdir -p "$(dirname "$OUT")" && "$TOOLS/bin/x86_64-buildroot-linux-gnu-g++" -shared -fPIC -Wl,--build-id=none -Wl,-soname,libtally_unit.so -o "$OUT" "$SRCS_SRC"',
    labels = [
        f"cc:ld:-L{_PKG}/tally/lib",
        "cc:ld:-ltally_unit",
    ],
    tools = ["//compilers:gcc"],
)

cc_library(
    name = "total",
    srcs = ["csrc/total.cpp"],
    hdrs = ["csrc/total.h"],
    includes = ["csrc"],
    private_hdrs = ["csrc/unit.h"],
)

cuda_library(
    name = "fill",
    srcs = ["csrc/fill.cu"],
    hdrs = ["csrc/fill.h"],
)

# Each extension, and the package, twice: the second set shares no compile of a
# binding, and no link, with the first.
for suffix in [
    "",
    "_again",
]:
    python_extension(
        name = "total_ext" + suffix,
        srcs = ["csrc/total_binding.cpp"],
        module = "tally.core.ops._total",
        runpath = ["$ORIGIN/../../lib"],
        deps = [
            ":pybind11",
            ":python_headers",
            ":total",
            ":unit",
        ],
    )

    # A kernel, with a CUDA runtime of its own.
    python_extension(
        name = "fill_ext" + suffix,
        srcs = ["csrc/fill_binding.cpp"],
        module = "tally._fill",
        deps = [
            ":fill",
            ":python_headers",
            "//toolkit:cudart_static",
        ],
    )

    python_extension_package(
        name = "tally" + suffix,
        srcs = [
            "tally/__init__.py",
            "tally/core/__init__.py",
            "tally/core/ops/__init__.py",
            ":unit",
        ],
        distribution = "tally",
        extensions = [
            ":fill_ext" + suffix,
            ":total_ext" + suffix,
        ],
        version = "0.1.0",
    )

# The same kernel with the shared runtime, at the top of sys.path.
python_extension(
    name = "_fill",
    srcs = ["csrc/fill_binding.cpp"],
    deps = [
        ":fill",
        ":python_headers",
    ],
)

# A torch extension of a package. Its binding uses CPython alone, so nothing of
# torch is compiled.
torch_extension(
    name = "torch_ext",
    srcs = ["csrc/torch_binding.cpp"],
    module = "tally.core._torch",
    runpath = ["$ORIGIN/../../torch/lib"],
    deps = [f"{_TORCH_EXTENSION}:torch_headers"],
)

_SUFFIX = ".cpython-313-x86_64-linux-gnu.so"

_WHEEL = "tally-0.1.0-cp313-cp313-linux_x86_64.whl"

# Two builds of the same sources give the same extensions and wheel.
gentest(
    name = "determinism_test",
    data = [
        ":fill_ext",
        ":fill_ext_again",
        ":tally_again_whl",
        ":tally_whl",
        ":total_ext",
        ":total_ext_again",
    ],
    no_test_output = True,
    test_cmd = " && ".join([
        f"cmp {_PKG}/total_ext.ext/tally/core/ops/_total{_SUFFIX} {_PKG}/total_ext_again.ext/tally/core/ops/_total{_SUFFIX}",
        f"cmp {_PKG}/fill_ext.ext/tally/_fill{_SUFFIX} {_PKG}/fill_ext_again.ext/tally/_fill{_SUFFIX}",
        f"cmp {_PKG}/tally.dist/{_WHEEL} {_PKG}/tally_again.dist/{_WHEEL}",
    ]),
)

# The wheel is for one CPython on Linux x86_64, with each extension in the
# package its name says.
gentest(
    name = "wheel_test",
    data = {
        "python": [f"{_TORCH_EXTENSION}:python"],
        "wheel": [":tally_whl"],
    },
    no_test_output = True,
    test_cmd = " && ".join([
        f'test "$(ls "$DATA_WHEEL")" = {_WHEEL}',
        '"$DATA_PYTHON/bin/python3.13" -I -m zipfile -e "$DATA_WHEEL/' + _WHEEL + '" unpacked',
        "(cd unpacked && find . -type f | sort) > files",
        "printf './%s\\n' " + " ".join([
            "tally-0.1.0.dist-info/METADATA",
            "tally-0.1.0.dist-info/RECORD",
            "tally-0.1.0.dist-info/WHEEL",
            "tally-0.1.0.dist-info/top_level.txt",
            "tally/__init__.py",
            f"tally/_fill{_SUFFIX}",
            "tally/core/__init__.py",
            "tally/core/ops/__init__.py",
            f"tally/core/ops/_total{_SUFFIX}",
            "tally/lib/libtally_unit.so",
        ]) + " | sort | diff -u - files",
        "grep -x 'Root-Is-Purelib: false' unpacked/tally-0.1.0.dist-info/WHEEL",
        "grep -x 'Tag: cp313-cp313-linux_x86_64' unpacked/tally-0.1.0.dist-info/WHEEL",
        "test \"$(cat unpacked/tally-0.1.0.dist-info/top_level.txt)\" = tally",
    ]),
)

# What each file asks the loader for: a module that calls no CUDA needs none,
# one with a kernel the shared runtime unless it holds its own, and a torch
# extension torch's libraries and the shared runtime, called or not.
gentest(
    name = "dynamic_test",
    data = [
        ":_fill",
        ":fill_ext",
        ":torch_ext",
        ":total_ext",
    ],
    no_test_output = True,
    test_cmd = " && ".join([
        f"readelf -d {_PKG}/total_ext.ext/tally/core/ops/_total{_SUFFIX} > total",
        "grep 'NEEDED.*libtally_unit.so' total",
        "! grep 'NEEDED.*libcudart' total",
        "grep 'R.*PATH.*\\[$ORIGIN/../../lib\\]' total",
        f"readelf -d {_PKG}/fill_ext.ext/tally/_fill{_SUFFIX} > static",
        "grep -q NEEDED static",
        "! grep 'NEEDED.*libcudart' static",
        f"readelf -d {_PKG}/_fill.ext/_fill{_SUFFIX} > shared",
        "grep 'NEEDED.*libcudart.so' shared",
        f"readelf -d {_PKG}/torch_ext.ext/tally/core/_torch{_SUFFIX} > torch",
        "grep 'NEEDED.*libtorch_python.so' torch",
        "grep 'NEEDED.*libcudart.so' torch",
        "grep 'R.*PATH.*\\[$ORIGIN/../../torch/lib\\]' torch",
    ]),
)

# The CPython the extensions are built for imports them. A .pex of the package
# does too; its interpreter runs when it is built.
if CONFIG.HOSTOS == "linux" and CONFIG.HOSTARCH == "amd64":
    python_binary(
        name = "importer",
        interpreter = f"{_TORCH_EXTENSION}:python|python3",
        main = "importer.py",
        deps = [":tally"],
    )

    # The CUDA runtime answers with an error's name whether or not there is a
    # GPU.
    gentest(
        name = "import_test",
        data = {
            "importer": ["importer.py"],
            "package": [":tally"],
            "pex": [":importer"],
            "python": [f"{_TORCH_EXTENSION}:python"],
            "shared": [":_fill"],
            "toolkit": [CONFIG.CUDA.TOOLKIT],
        },
        no_test_output = True,
        test_cmd = " && ".join([
            'export PYTHONDONTWRITEBYTECODE=1 python="$PWD/$DATA_PYTHON/bin/python3.13"',
            'PYTHONPATH="$PWD/$DATA_PACKAGE" "$python" "$DATA_IMPORTER"',
            "$DATA_PEX",
            'PYTHONPATH="$PWD/$DATA_PACKAGE" "$python" -c \'from tally import _fill; assert _fill.filled(4, 1.0).startswith("cuda")\'',
            'PYTHONPATH="$PWD/$DATA_SHARED" LD_LIBRARY_PATH="$DATA_TOOLKIT/lib" "$python" -c \'import _fill; assert _fill.filled(4, 1.0).startswith("cuda")\'',
        ]),
    )
