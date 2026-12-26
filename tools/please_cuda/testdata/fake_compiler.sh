#!/bin/sh
# A stand-in for nvcc and the host compiler in please_cuda's tests, installed
# in the bin directory of a fake toolkit and of a fake host compiler. It adds
# its name and arguments, as one line, to $TMPDIR/compiler.log. Then:
#   -dM ...                      prints the macros beside it, and records
#                                nothing more
#   -M -MF <depfile> ... <src>   writes a depfile for src
#   -c <src> -o <out>            copies fixture.o, beside bin/, to out, and
#                                writes the --time file when given one
# and records how it was last run in $TMPDIR (its path as given, its name,
# arguments, environment and working directory). A source named fail.cu or
# fail.cpp fails with status 3, as a compile error would, and escape.cu's
# depfile names a header above the sandbox.
set -eu

bin=$(dirname "$0")
echo "$(basename "$0") $*" >> "$TMPDIR/compiler.log"
if [ "$1" = -dM ]; then
    cat "$bin/macros"
    exit 0
fi
echo "$0" > "$TMPDIR/compiler.path"
basename "$0" > "$TMPDIR/compiler.name"
printf '%s\n' "$@" > "$TMPDIR/compiler.args"
env > "$TMPDIR/compiler.env"
pwd -P > "$TMPDIR/compiler.cwd"

depfile=
src=
out=
time=
device=
for arg in "$@"; do
    src=$arg
done
while [ $# -gt 0 ]; do
    case "$1" in
    -MF) depfile=$2 ;;
    -c) src=$2 ;;
    -o) out=$2 ;;
    --time) time=$2 ;;
    --offload-device-only) device=pkg/device_only.h ;;
    esac
    shift
done

case "$src" in
*fail.cu | *fail.cpp)
    echo "fake compiler: $src: failing as asked" >&2
    exit 3
    ;;
esac

if [ -n "$depfile" ]; then
    src=$(printf '%s' "$src" | sed 's/ /\\ /g')
    case "$src" in
    *escape.cu)
        printf 'obj: %s ../outside.h\n' "$src" > "$depfile"
        ;;
    *)
        # Beside the sandbox's headers, the compiler's own and the machine's.
        printf 'obj: %s ./pkg/a.h \\\n  pkg/b\\ h.h pkg/d$$x.h %s \\\n' "$src" "$device" > "$depfile"
        for header in "$bin"/../include/*; do
            [ -f "$header" ] || continue
            printf ' %s/..//include/%s' "$bin" "${header##*/}" >> "$depfile"
        done
        printf ' /bin/sh\n' >> "$depfile"
        ;;
    esac
fi

if [ -n "$out" ]; then
    cp "$bin/../fixture.o" "$out"
    if [ -n "$time" ]; then
        # The header line nvcc 13.2 writes, and one row in its form.
        echo 'source file name , phase name , phase input files , phase output file , arch , tool, metric , unit' >> "$time"
        echo 'k.cu , cudafe++ , k.cpp4.ii  , k.cudafe1.cpp , compute_90 , nvcc , 118.9090 , ms' >> "$time"
    fi
fi
