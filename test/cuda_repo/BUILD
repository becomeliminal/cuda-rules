subinclude("//build_defs:cuda")

# test/torch_extension's package, as a third-party one is fetched: from this
# repository's own archive, whose BUILD file is not read.
cuda_repo(
    name = "vector_add",
    data = [":headers"],
    extensions = [":vector_add_ext"],
    git_repo = "becomeliminal/cuda-rules",
    git_revision = "v2.0.0",
    hashes = ["03363c3f6acf317fb2465f7e445a65649512c54fdd81248f82a986c1bb250bda"],
    requires = [
        "torch>=2.13,<3",
        "numpy",
    ],
    subdir = "test/torch_extension",
    version = "0.1.0",
)

cuda_library(
    name = "kernels",
    srcs = ["csrc/*.cu"],
    hdrs = ["csrc/*.h"],
    cuda_flags = ['-DPACKAGE="vector_add"'],
    includes = ["csrc"],
    repo = ":vector_add",
    deps = ["//test/torch_extension:torch_headers"],
)

torch_extension(
    name = "vector_add_ext",
    srcs = ["csrc/binding.cpp"],
    repo = ":vector_add",
    deps = [":kernels"],
)

# The library's header, installed inside the package.
cuda_repo_files(
    name = "headers",
    srcs = ["*.h"],
    prefix = "vector_add/include",
    repo = ":vector_add",
    subdir = "csrc",
)

_WHEEL = "vector_add-0.1.0-cp313-cp313-linux_x86_64.whl"

# The wheel has the package's Python, its extension, its header, and what version and
# requires say.
gentest(
    name = "cuda_repo_test",
    data = {
        "python": ["//test/torch_extension:python"],
        "wheel": [":vector_add_whl"],
    },
    no_test_output = True,
    test_cmd = " && ".join([
        f'test "$(ls "$DATA_WHEEL")" = {_WHEEL}',
        '"$DATA_PYTHON/bin/python3.13" -I -m zipfile -e "$DATA_WHEEL/' + _WHEEL + '" unpacked',
        "(cd unpacked && find . -type f | sort) > files",
        "printf './%s\\n' vector_add-0.1.0.dist-info/METADATA vector_add-0.1.0.dist-info/RECORD " +
        "vector_add-0.1.0.dist-info/WHEEL vector_add-0.1.0.dist-info/top_level.txt " +
        "vector_add/__init__.py vector_add/include/vector_add_kernel.h vector_add_ext.cpython-313-x86_64-linux-gnu.so | sort | diff -u - files",
        "grep Requires-Dist unpacked/vector_add-0.1.0.dist-info/METADATA > requires",
        "printf 'Requires-Dist: %s\\n' 'torch>=2.13,<3' numpy | diff -u - requires",
    ]),
)

# The same source, given as a download.
cuda_repo_download(
    name = "source",
    git_repo = "becomeliminal/cuda-rules",
    git_revision = "v2.0.0",
    hashes = ["03363c3f6acf317fb2465f7e445a65649512c54fdd81248f82a986c1bb250bda"],
    subdir = "test/torch_extension",
)

cuda_repo(
    name = "vector_add_downloaded",
    srcs = ["vector_add/*.py"],
    download = ":source",
    version = "0.1.0",
)

def _write_labels(name:str):
    labels = get_labels("//test/cuda_repo:vector_add", "cuda_repo:")
    labels += get_labels("//test/cuda_repo:vector_add_downloaded", "cuda_repo:")
    set_command(name, "printf '%s\\n' " + " ".join(labels) + " > \"$OUT\"")

# What each is pinned at, as a rule that depends on it reads it.
genrule(
    name = "labels",
    outs = ["labels"],
    cmd = "false",
    pre_build = _write_labels,
    deps = [
        ":vector_add",
        ":vector_add_downloaded",
    ],
)

gentest(
    name = "labels_test",
    data = [":labels"],
    no_test_output = True,
    test_cmd = "printf '%s\\n' vector_add@v2.0.0 vector_add_downloaded@0.1.0 | diff -u - \"$DATA\"",
)
