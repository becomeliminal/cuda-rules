# gcc 14.3.0, binutils 2.43.1 and glibc 2.41: Bootlin's
# x86-64--glibc--stable-2025.08-1. It is relocatable: its wrapper finds its
# sysroot from its own path.
genrule(
    name = "_gcc_archive",
    outs = ["gcc.tar.xz"],
    cmd = 'curl -fsSL --retry 5 --retry-all-errors --retry-delay 2 -o "$OUT" "https://toolchains.bootlin.com/downloads/releases/toolchains/x86-64/tarballs/x86-64--glibc--stable-2025.08-1.tar.xz"',
    hashes = ["760acd5c3159448b618e237b61935335baada74fe0cdc0d7611826cb49b41c8c"],
)

# Without the sysroot's /dev and /etc, whose links (/dev/stdin, /etc/mtab) name
# files that only a running system has: Please refuses an output holding one.
build_rule(
    name = "gcc",
    srcs = [":_gcc_archive"],
    outs = ["gcc"],
    binary = True,
    cmd = "mkdir gcc && tar -xJf $SRCS -C gcc --strip-components=1 --exclude='*/sysroot/dev' --exclude='*/sysroot/etc'",
    entry_points = {
        "g++": "gcc/bin/x86_64-buildroot-linux-gnu-g++",
        "gcc": "gcc/bin/x86_64-buildroot-linux-gnu-gcc",
    },
    visibility = ["PUBLIC"],
)

_LLVM = "LLVM-23.1.8-Linux-X64"

# clang 23.1.8, the first release line that supports CUDA 13.2, from LLVM's own
# archive: the compiler, the tools it device-links with, and its own headers. A
# copy of gcc stands inside it, and clang reads <driver>.cfg from its own
# directory, so it compiles and links against that gcc's libstdc++ and glibc
# wherever the directory is, with no flag from whoever runs it.
#
# One action downloads, checks and unpacks, so the 2.0 GB archive is never an
# output: some remote execution servers refuse a file of that size.
build_rule(
    name = "clang",
    srcs = {"gcc": [":gcc"]},
    outs = ["clang"],
    binary = True,
    build_timeout = 1800,
    cmd = " && ".join([
        f"curl -fsSL --retry 5 --retry-all-errors --retry-delay 2 -o llvm.tar.xz https://github.com/llvm/llvm-project/releases/download/llvmorg-23.1.8/{_LLVM}.tar.xz",
        'echo "086f7f95f2273575072ad9adaabb5336eaa81ea3a9636543c08ef956de4e3d9e  llvm.tar.xz" | sha256sum -c -',
        "mkdir clang",
        "tar -xJf llvm.tar.xz -C clang --strip-components=1 " + " ".join([
            f"{_LLVM}/{member}"
            for member in [
                "bin/clang",
                "bin/clang++",
                "bin/clang-23",
                "bin/clang-linker-wrapper",
                "bin/clang-nvlink-wrapper",
                "bin/llvm-objcopy",
                "bin/llvm-offload-binary",
                "lib/clang",
            ]
        ]),
        "rm llvm.tar.xz",
        "cp -R $SRCS_GCC clang/gcc",
        "printf '%s\\n' --target=x86_64-buildroot-linux-gnu '--gcc-toolchain=<CFGDIR>/../gcc' '--sysroot=<CFGDIR>/../gcc/x86_64-buildroot-linux-gnu/sysroot' > clang/bin/clang.cfg",
        "cp clang/bin/clang.cfg clang/bin/clang++.cfg",
    ]),
    entry_points = {
        "clang": "clang/bin/clang",
        "clang++": "clang/bin/clang++",
    },
    visibility = ["PUBLIC"],
)
