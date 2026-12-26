filegroup(
    name = "release",
    srcs = ["release.build_defs"],
    visibility = [
        "//package/...",
        "//tools/please_cuda/...",
    ],
)

subinclude(":release")

# The released please_cuda, the plugin's default PleaseCudaTool. :please_cuda is
# the host's; :please_cuda_<os>_<arch> are the others, for a host whose actions
# run elsewhere (a Mac using Linux remote execution sets PleaseCudaTool to
# :please_cuda_linux_amd64).
for platform, hash in PLEASE_CUDA_HASHES.items():
    remote_file(
        name = "please_cuda" if platform == f"{CONFIG.HOSTOS}_{CONFIG.HOSTARCH}" else f"please_cuda_{platform}",
        binary = True,
        hashes = [hash],
        licences = ["Apache-2.0"],
        url = f"https://github.com/becomeliminal/cuda-rules/releases/download/please-cuda-v{PLEASE_CUDA_VERSION}/please_cuda-{PLEASE_CUDA_VERSION}-{platform}",
        visibility = ["PUBLIC"],
    )
