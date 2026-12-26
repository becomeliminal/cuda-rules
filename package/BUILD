subinclude("//tools:release")

# please_cuda for every platform a user's host can be, each cross-compiled from
# whatever host runs the build by the zig the zig plugin pins. zig cc is run
# itself, not through that plugin's C toolchain, which targets no macOS but the
# host's. release.yaml publishes these.
#
# Linux's are static, with musl, so they run on any distribution. macOS has no
# static libc: its two link libSystem alone.
_TARGETS = {
    "darwin_amd64": "x86_64-macos",
    "darwin_arm64": "aarch64-macos",
    "linux_amd64": "x86_64-linux-musl -static",
    "linux_arm64": "aarch64-linux-musl -static",
}

_builds = [build_rule(
    name = f"please_cuda_{platform}",
    srcs = {
        "c": ["//tools/please_cuda:srcs|c"],
        "h": ["//tools/please_cuda:srcs|h"],
    },
    outs = [f"please_cuda-{PLEASE_CUDA_VERSION}-{platform}"],
    binary = True,
    building_description = "Compiling...",
    cmd = "ZIG_LOCAL_CACHE_DIR=$TMP_DIR/zig-local ZIG_GLOBAL_CACHE_DIR=$TMP_DIR/zig-global " +
          f"$TOOLS_ZIG cc -target {target} " + " ".join(PLEASE_CUDA_CFLAGS) + " -O2 -s -o $OUT $SRCS_C",
    tools = {"zig": ["///zig//:toolchain|zig"]},
    visibility = ["PUBLIC"],
) for platform, target in sorted(_TARGETS.items())]

filegroup(
    name = "please_cuda_release_files",
    srcs = _builds,
)

# The pins in tools/release.build_defs are the hashes of what this checkout
# builds on a Linux host, which is what release.yaml builds on. A change to
# please_cuda fails here until it is re-pinned (and its version bumped), so a
# release can never ship bytes the default PleaseCudaTool would refuse.
#
# Linux hosts only: on a Mac, zig uses the Mac's own SDK for the build that
# targets it, so those bytes may differ.
if CONFIG.HOSTOS == "linux":
    gentest(
        name = "release_hashes_test",
        data = _builds,
        no_test_output = True,
        test_cmd = "; ".join(["status=0"] + [
            f"got=$(shasum -a 256 package/please_cuda-{PLEASE_CUDA_VERSION}-{platform} | cut -d' ' -f1); test \"$got\" = {hash} || {{ echo \"{platform}: built $got, pinned {hash}\"; status=1; }}"
            for platform, hash in sorted(PLEASE_CUDA_HASHES.items())
        ] + ["exit $status"]),
    )
