subinclude("//build_defs:cuda")

subinclude("//toolkit/redist:" + CONFIG.CUDA.CUDA_VERSION)

_PKG = package_name()

# Three small components of NVIDIA's: headers alone, a library, and one whose
# archive has a README beside its LICENSE.
_COMPONENTS = [
    "cuda_crt",
    "cuda_cudart",
    "cuda_documentation",
]

# All of them in one toolkit, and a toolkit of each.
cuda_toolkit(
    name = "merged",
    components = _COMPONENTS,
    redist = CUDA_REDIST,
    version = CONFIG.CUDA.CUDA_VERSION,
)

for component in _COMPONENTS:
    cuda_toolkit(
        name = component,
        components = [component],
        redist = CUDA_REDIST,
        version = CONFIG.CUDA.CUDA_VERSION,
    )

# The merged toolkit holds what the others hold, no more and no less, and each
# component's licence and README at its own path.
gentest(
    name = "components_test",
    data = {
        "each": [f":{component}" for component in _COMPONENTS],
        "merged": [":merged"],
    },
    no_test_output = True,
    test_cmd = " && ".join([
        'list() { (cd "$1" && find . ! -type d); }',
        "for toolkit in $DATA_EACH; do list $toolkit; done | sort -u > want",
        "list $DATA_MERGED | sort > got",
        "diff -u want got",
        "find $DATA_MERGED -name LICENSE -o -name README | sort > licences",
        "printf '%s\\n' " + " ".join([
            f"$DATA_MERGED/share/licenses/{path}"
            for path in [
                "cuda_crt/LICENSE",
                "cuda_cudart/LICENSE",
                "cuda_documentation/LICENSE",
                "cuda_documentation/README",
            ]
        ]) + " | diff -u - licences",
        "test -f $DATA_MERGED/lib64/libcudart_static.a",
        # A component with no lib has no link to one.
        f"test ! -L {_PKG}/cuda_crt/lib64",
    ]),
)
