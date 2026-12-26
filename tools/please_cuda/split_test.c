/*
 * please_cuda ptx, cubin and host with the real toolkit and each host compiler
 * nvcc supports: together they write the object compile writes, and a change to
 * host code alone leaves every input of a cubin as it was.
 */
#include "test_support.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define MAX_ARCHS 2

/* One case: the source, its GPU generations, and the virtual archs nvcc
 * compiles them through. NULL ends each list. */
struct archs {
    const char *name;
    const char *src;
    const char *archs[MAX_ARCHS + 1];
    const char *virtuals[MAX_ARCHS + 1];
};

#define ADD "pkg/add.cu"
#define NAMED_LIKE_NVCC "pkg/tmpxft_deadbeef_kernel.cu"

static const struct archs CASES[] = {
    {"sm90", ADD, {"sm_90"}, {"compute_90"}},
    {"sm80_sm90", ADD, {"sm_80", "sm_90"}, {"compute_80", "compute_90"}},
    {"sm90_ptx", ADD, {"sm_90", "compute_90"}, {"compute_90"}},
    {"ptx", ADD, {"compute_90"}, {"compute_90"}},
    /* A source named as nvcc names its own files. */
    {"named_like_nvcc", NAMED_LIKE_NVCC, {"sm_90"}, {"compute_90"}},
};

static int run(int (*command)(int, char **), const struct pc_list *args) {
    return command((int)args->len, args->items);
}

static void add_all(struct pc_list *args, const char *const *words) {
    for (; *words; words++) {
        pc_list_add(args, *words);
    }
}

/* The flags that name the compilers. */
static void add_compilers(struct pc_list *args, const struct test_compilers *compilers) {
    add_all(args, (const char *const[]){"--toolkit", compilers->toolkit, "--device-compiler", compilers->device,
                                        "--host-compiler", compilers->host, "--host-root", compilers->host_root, NULL});
}

/* What compile, ptx and host all take. */
static void add_compilation(struct pc_list *args, const struct test_compilers *compilers, const char *src,
                            const char *mirror) {
    add_compilers(args, compilers);
    add_all(args, (const char *const[]){"--mirror", mirror, "--src", src, NULL});
}

/* Appends flag and <arch>=<dir>/<arch><suffix>. */
static void add_arch_file(struct pc_list *args, const char *flag, const char *arch, const char *dir,
                          const char *suffix) {
    pc_list_add(args, flag);
    pc_list_take(args, pc_format("%s=%s/%s%s", arch, dir, arch, suffix));
}

static void scan(const struct test_compilers *compilers, const struct archs *archs, const char *mirror) {
    struct pc_list args = {0};
    add_compilers(&args, compilers);
    add_all(&args, (const char *const[]){"--src", archs->src, "--out", mirror,
                                         "--default-cuda-flags", "-O3 -std=c++17", "--default-cxx-flags", "", NULL});
    for (const char *const *arch = archs->archs; *arch; arch++) {
        add_all(&args, (const char *const[]){"--arch", *arch, NULL});
    }
    CHECK(run(pc_scan, &args) == 0);
    pc_list_free(&args);
}

static void ptx_args(struct pc_list *args, const struct test_compilers *compilers, const struct archs *archs,
                     const char *mirror, const char *dir) {
    add_compilation(args, compilers, archs->src, mirror);
    pc_list_add(args, "--host-code");
    pc_list_take(args, pc_format("%s/add.cudafe1.cpp", dir));
    pc_list_add(args, "--stub");
    pc_list_take(args, pc_format("%s/add.cudafe1.stub.c", dir));
    for (const char *const *arch = archs->virtuals; *arch; arch++) {
        add_arch_file(args, "--ptx", *arch, dir, ".ptx");
    }
    for (const char *const *arch = archs->archs; *arch; arch++) {
        if (strncmp(*arch, "sm_", 3) == 0) {
            add_arch_file(args, "--ptxas", *arch, dir, ".ptxas");
        }
    }
}

static void host_args(struct pc_list *args, const struct test_compilers *compilers, const struct archs *archs,
                      const char *mirror, const char *dir, const char *out) {
    add_compilation(args, compilers, archs->src, mirror);
    pc_list_add(args, "--host-code");
    pc_list_take(args, pc_format("%s/add.cudafe1.cpp", dir));
    pc_list_add(args, "--stub");
    pc_list_take(args, pc_format("%s/add.cudafe1.stub.c", dir));
    add_all(args, (const char *const[]){"--out", out, NULL});
    for (const char *const *arch = archs->archs; *arch; arch++) {
        if (strncmp(*arch, "sm_", 3) == 0) {
            add_arch_file(args, "--cubin", *arch, dir, ".cubin");
        } else {
            add_arch_file(args, "--ptx", *arch, dir, ".ptx");
        }
    }
}

static void cubin(const struct test_compilers *compilers, const char *arch, const char *dir) {
    struct pc_list args = {0};
    add_all(&args, (const char *const[]){"--toolkit", compilers->toolkit, "--ptxas", NULL});
    pc_list_take(&args, pc_format("%s/%s.ptxas", dir, arch));
    pc_list_add(&args, "--ptx");
    pc_list_take(&args, pc_format("%s/compute_%s.ptx", dir, arch + strlen("sm_")));
    pc_list_add(&args, "--out");
    pc_list_take(&args, pc_format("%s/%s.cubin", dir, arch));
    CHECK(run(pc_cubin, &args) == 0);
    pc_list_free(&args);
}

/* Compiles the source whole, to <dir>/whole.o, and in steps, to
 * <dir>/split.o, and compares the two. */
static void check_split(const struct test_compilers *compilers, const struct archs *archs, const char *dir) {
    char *mirror = pc_format("%s/mirror", dir);
    char *whole = pc_format("%s/whole.o", dir);
    char *split = pc_format("%s/split.o", dir);
    struct pc_list args = {0};
    scan(compilers, archs, mirror);

    add_compilation(&args, compilers, archs->src, mirror);
    add_all(&args, (const char *const[]){"--out", whole, NULL});
    CHECK(run(pc_compile, &args) == 0);
    pc_list_free(&args);

    ptx_args(&args, compilers, archs, mirror, dir);
    CHECK(run(pc_ptx, &args) == 0);
    pc_list_free(&args);
    for (const char *const *arch = archs->archs; *arch; arch++) {
        if (strncmp(*arch, "sm_", 3) == 0) {
            cubin(compilers, *arch, dir);
        }
    }
    host_args(&args, compilers, archs, mirror, dir, split);
    CHECK(run(pc_host, &args) == 0);
    pc_list_free(&args);

    size_t whole_len = 0;
    size_t split_len = 0;
    char *whole_bytes = test_read(whole, &whole_len);
    char *split_bytes = test_read(split, &split_len);
    CHECK(split_len == whole_len && memcmp(split_bytes, whole_bytes, whole_len) == 0);
    free(split_bytes);
    free(whole_bytes);
    free(split);
    free(whole);
    free(mirror);
}

/* Whether the file named has the same bytes in both directories. */
static int same(const char *a, const char *b, const char *file) {
    char *a_path = pc_format("%s/%s", a, file);
    char *b_path = pc_format("%s/%s", b, file);
    size_t a_len = 0;
    size_t b_len = 0;
    char *a_bytes = test_read(a_path, &a_len);
    char *b_bytes = test_read(b_path, &b_len);
    int equal = a_len == b_len && memcmp(a_bytes, b_bytes, a_len) == 0;
    free(b_bytes);
    free(a_bytes);
    free(b_path);
    free(a_path);
    return equal;
}

/* Rewrites a file of the package with every from replaced by to, which must be
 * as long. */
static void edit(const char *path, const char *from, const char *to) {
    size_t len = 0;
    char *text = test_read(path, &len);
    char *at = strstr(text, from);
    CHECK(at != NULL && strlen(from) == strlen(to));
    memcpy(at, to, strlen(to));
    test_write(path, text, len, 0644);
    free(text);
}

/* A change to the source's host code, and one to a header's, reach the object
 * and nothing a cubin reads. One to device code reaches the PTX. */
static void test_edits(const struct test_compilers *compilers, const char *dir) {
    const struct archs *archs = &CASES[0];
    char *before = pc_format("%s/before", dir);
    check_split(compilers, archs, before);
    const struct {
        const char *name;
        const char *path;
        const char *from;
        const char *to;
        int device;
    } edits[] = {
        {"source", "pkg/add.cu", "return 1 + add_header_version", "return 2 + add_header_version", 0},
        {"header", "pkg/add.h", "add_header_version() { return 1", "add_header_version() { return 2", 0},
        {"device", "pkg/add.h", "return a + b", "return a - b", 1},
    };
    for (size_t i = 0; i < sizeof edits / sizeof *edits; i++) {
        char *after = pc_format("%s/%s", dir, edits[i].name);
        edit(edits[i].path, edits[i].from, edits[i].to);
        check_split(compilers, archs, after);
        CHECK(!same(before, after, "split.o"));
        CHECK(same(before, after, "compute_90.ptx") == !edits[i].device);
        CHECK(same(before, after, "sm_90.ptxas"));
        edit(edits[i].path, edits[i].to, edits[i].from);
        free(after);
    }
    /* What a cubin reads names no directory of this build. */
    char *recorded = pc_format("%s/sm_90.ptxas", before);
    char *command = test_read(recorded, NULL);
    CHECK_STRING(command, "ptxas\n-arch=sm_90\n-m64\n@PTX@\n-o\n@CUBIN@\n");
    free(command);
    free(recorded);
    free(before);
}

static void test_failures(const struct test_compilers *compilers, const char *dir) {
    const struct archs *archs = &CASES[0];
    char *mirror = pc_format("%s/before/mirror", dir);
    char *files = pc_format("%s/before", dir);
    char *out = pc_format("%s/failed.o", dir);
    struct pc_list args = {0};

    /* The ptx action and the source disagree about the archs. */
    const struct archs none = {"none", ADD, {NULL}, {NULL}};
    ptx_args(&args, compilers, &none, mirror, dir);
    CHECK(run(pc_ptx, &args) == PC_USAGE);
    CHECK_STRING(pc_error, "pkg/add.cu: no --ptx for compute_90, which nvcc compiles it for");
    pc_list_free(&args);
    ptx_args(&args, compilers, &CASES[3], mirror, dir);
    CHECK(run(pc_ptx, &args) == PC_USAGE);
    CHECK_STRING(pc_error, "pkg/add.cu: no --ptxas for sm_90, which nvcc compiles it for");
    pc_list_free(&args);
    ptx_args(&args, compilers, &CASES[1], mirror, dir);
    CHECK(run(pc_ptx, &args) == PC_USAGE);
    CHECK_STRING(pc_error, "pkg/add.cu: --ptx is given for compute_80, which the source is not compiled for");
    pc_list_free(&args);

    host_args(&args, compilers, &none, mirror, files, out);
    CHECK(run(pc_host, &args) == PC_USAGE);
    CHECK_STRING(pc_error, "pkg/add.cu: no --cubin for sm_90, which the object holds");
    pc_list_free(&args);
    host_args(&args, compilers, &CASES[1], mirror, files, out);
    CHECK(run(pc_host, &args) == PC_USAGE);
    CHECK_STRING(pc_error, "pkg/add.cu: --cubin is given for sm_80, which the source is not compiled for");
    pc_list_free(&args);
    CHECK(!test_exists(out));

    /* A step's failure is the action's, with the step's status. */
    edit("pkg/add.cu", "out[i] =", "absent =");
    char *broken = pc_format("%s/broken", dir);
    char *broken_mirror = pc_format("%s/mirror", broken);
    scan(compilers, archs, broken_mirror);
    ptx_args(&args, compilers, archs, broken_mirror, broken);
    CHECK(run(pc_ptx, &args) != 0);
    CHECK(strncmp(pc_error, "pkg/add.cu: cudafe++ exited with status ", 40) == 0);
    pc_list_free(&args);
    free(broken_mirror);
    free(broken);

    /* So is nvcc's, when it will not list the steps. */
    const char refused[] = "--compiler-bindir\n@HOST@\n--no-such-flag\n";
    test_write("refused/.please_cuda/argv", refused, strlen(refused), 0644);
    ptx_args(&args, compilers, archs, "refused", dir);
    CHECK(run(pc_ptx, &args) != 0);
    CHECK(strncmp(pc_error, "pkg/add.cu: nvcc -dryrun exited with status ", 44) == 0);
    pc_list_free(&args);

    /* A flag that is not <arch>=<file>. */
    add_compilation(&args, compilers, archs->src, mirror);
    add_all(&args, (const char *const[]){"--cubin", "sm_90", NULL});
    CHECK(run(pc_host, &args) == PC_USAGE);
    CHECK_STRING(pc_error, "--cubin sm_90: not <arch>=<file>");
    pc_list_free(&args);
    free(out);
    free(files);
    free(mirror);
}

/* Copies one of the package's files into the sandbox. */
static void add_file(const char *data, const char *path) {
    char *from = test_data(data);
    size_t len = 0;
    char *text = test_read(from, &len);
    test_write(path, text, len, 0644);
    free(text);
    free(from);
}

/* The toolkit's nvcc with the host compiler that is program of the directory
 * root names. */
static void nvcc_with(const char *root, const char *program, struct test_compilers *compilers) {
    char *toolkit = test_data("TOOLKIT");
    char *host_root = test_data(root);
    compilers->device = PC_DEVICE_NVCC_NAME;
    compilers->toolkit = realpath(toolkit, NULL);
    compilers->host_root = realpath(host_root, NULL);
    CHECK(compilers->toolkit != NULL && compilers->host_root != NULL);
    compilers->host = pc_format("%s/%s", compilers->host_root, program);
    free(host_root);
    free(toolkit);
}

/* clang compiles a .cu source in one run. */
static void test_clang(const struct test_compilers *nvcc_clang, const char *dir) {
    struct test_compilers clang = *nvcc_clang;
    clang.device = PC_DEVICE_CLANG_NAME;
    char *mirror = pc_format("%s/clang_mirror", dir);
    struct pc_list args = {0};
    scan(&clang, &CASES[0], mirror);
    ptx_args(&args, &clang, &CASES[0], mirror, dir);
    CHECK(run(pc_ptx, &args) == PC_USAGE);
    CHECK_STRING(pc_error, "pkg/add.cu: only a .cu source that nvcc compiles is compiled in steps");
    pc_list_free(&args);
    free(mirror);
}

int main(void) {
    test_start("split_test");
    struct test_compilers gcc = {0};
    struct test_compilers clang = {0};
    nvcc_with("GCC", "bin/x86_64-buildroot-linux-gnu-g++", &gcc);
    nvcc_with("CLANG", "bin/clang++", &clang);
    char *dir = test_scratch();
    char *tmp = pc_format("%s/tmp", dir);
    char *sandbox = pc_format("%s/sandbox", dir);
    CHECK(pc_mkdirs(tmp) == 0 && pc_mkdirs(sandbox) == 0);
    CHECK(setenv("TMPDIR", tmp, 1) == 0 && chdir(sandbox) == 0);
    add_file("SOURCE", ADD);
    add_file("SOURCE", NAMED_LIKE_NVCC);
    add_file("HEADER", "pkg/add.h");

    for (size_t i = 0; i < sizeof CASES / sizeof *CASES; i++) {
        char *gcc_dir = pc_format("%s/gcc_%s", dir, CASES[i].name);
        char *clang_dir = pc_format("%s/clang_%s", dir, CASES[i].name);
        check_split(&gcc, &CASES[i], gcc_dir);
        check_split(&clang, &CASES[i], clang_dir);
        free(clang_dir);
        free(gcc_dir);
    }
    test_edits(&gcc, dir);
    test_failures(&gcc, dir);
    test_clang(&clang, dir);

    /* No action leaves its working directory behind. */
    struct pc_list left = {0};
    test_tree(tmp, &left);
    CHECK(left.len == 0);
    CHECK(rmdir(tmp) == 0);

    free(sandbox);
    free(tmp);
    free(dir);
    test_compilers_free(&clang);
    test_compilers_free(&gcc);
    test_passed();
    return 0;
}
