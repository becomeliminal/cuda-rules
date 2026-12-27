/*
 * please_cuda, the CUDA plugin's tool. The build definitions lay out the
 * graph; every decision inside an action is made here.
 *
 *   please_cuda scan     COMPILERS --src FILE --out DIR
 *                        [--arch A]... [--include DIR]... [--isystem DIR]... [--define D]...
 *                        [--cuda-flag F]... [--cxx-flag F]... [--hdr FILE]... [--rdc] [--dlto]
 *                        --default-cuda-flags STR --default-cxx-flags STR [--torch]
 *   please_cuda compile  COMPILERS --mirror DIR --src FILE --out FILE [--time FILE]
 *   please_cuda ptx      COMPILERS --mirror DIR --src FILE --host-code FILE --stub FILE
 *                        [--ptx VIRTUAL_ARCH=FILE]... [--ptxas REAL_ARCH=FILE]...
 *   please_cuda cubin    --toolkit DIR --ptxas FILE --ptx FILE --out FILE
 *   please_cuda host     COMPILERS --mirror DIR --src FILE --host-code FILE --stub FILE
 *                        --out FILE [--ptx VIRTUAL_ARCH=FILE]... [--cubin REAL_ARCH=FILE]...
 *   please_cuda dlink    COMPILERS --out FILE [--arch A]... [--device-libs DIR]... [--dlto]
 *   please_cuda link     COMPILERS --module NAME --python-include DIR --out-dir DIR
 *                        [--ld FLAG]... [--alwayslink FILE]... [--device-libs DIR]...
 *                        [--runpath PATH]... [--torch] [--rdc] [--dlto] [--arch A]...
 *   please_cuda link     COMPILERS --executable FILE [--ld FLAG]... [--alwayslink FILE]...
 *                        [--device-libs DIR]... [--rdc] [--dlto] [--arch A]...
 *   please_cuda package  --distribution NAME --version V --out-tree DIR --out-wheel-dir DIR
 *                        [--py SRC=DEST]... [--extension DIR]... [--requires R]...
 *   please_cuda manifest --json FILE --out FILE
 *
 * COMPILERS is --toolkit DIR --device-compiler nvcc|clang --host-compiler PATH --host-root DIR.
 */
#include "please_cuda.h"

#include <string.h>

int main(int argc, char **argv) {
    if (argc >= 2 && strcmp(argv[1], "scan") == 0) {
        return pc_scan(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "compile") == 0) {
        return pc_compile(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "ptx") == 0) {
        return pc_ptx(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "cubin") == 0) {
        return pc_cubin(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "host") == 0) {
        return pc_host(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "dlink") == 0) {
        return pc_dlink(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "link") == 0) {
        return pc_link(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "package") == 0) {
        return pc_package(argc - 2, argv + 2);
    }
    if (argc >= 2 && strcmp(argv[1], "manifest") == 0) {
        return pc_manifest(argc - 2, argv + 2);
    }
    return pc_fail(PC_USAGE, "usage: please_cuda scan|compile|ptx|cubin|host|dlink|link|package|manifest [flags]");
}
