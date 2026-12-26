/*
 * please_cuda dlink: the objects it finds, the command with each pair of
 * compilers, the output, and its failures, with the fake compilers.
 */
#include "test_support.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static char *read_scratch(const char *tmp, const char *name) {
    char *path = pc_format("%s/%s", tmp, name);
    char *text = test_read(path, NULL);
    free(path);
    return text;
}

static void write_object(const char *path) {
    test_write(path, "object\n", 7, 0644);
}

/* The arguments of the last nvcc run were want, then -o and device_link.o in
 * a directory of its own under tmp. */
static void check_command(const char *tmp, const char *want) {
    char *name = read_scratch(tmp, "compiler.name");
    CHECK_STRING(name, "nvcc\n");
    free(name);
    char *args = read_scratch(tmp, "compiler.args");
    char *output = strstr(args, "\n-o\n");
    CHECK(output != NULL);
    char *image = pc_strdup(output + 4);
    output[1] = '\0';
    CHECK_STRING(args, want);
    free(args);
    char *scratch = pc_format("%s/please_cuda.", tmp);
    CHECK(strncmp(image, scratch, strlen(scratch)) == 0);
    const char *file = strrchr(image, '/');
    CHECK_STRING(file, "/device_link.o\n");
    free(scratch);
    free(image);
}

/* No directory of dlink's is left in tmp. */
static void check_scratch(const char *tmp) {
    struct pc_list files = {0};
    test_tree(tmp, &files);
    char *left = test_join(&files);
    CHECK_STRING(left, "compiler.args\ncompiler.cwd\ncompiler.env\ncompiler.log\ncompiler.name\ncompiler.path\n");
    free(left);
    pc_list_free(&files);
}

/* The output at path holds the bytes the fake compiler wrote, mode 0644. */
static void check_output(const char *path, const char *toolkit) {
    size_t len = 0;
    size_t want_len = 0;
    char *got = test_read(path, &len);
    char *fixture = pc_format("%s/fixture.o", toolkit);
    char *want = test_read(fixture, &want_len);
    free(fixture);
    CHECK(len == want_len && memcmp(got, want, len) == 0);
    struct stat info;
    CHECK(stat(path, &info) == 0 && (info.st_mode & 07777) == 0644);
    free(want);
    free(got);
}

static void test_command(const struct test_compilers *compilers, const char *tmp, const char *sandbox) {
    /* Found at any depth, in bytewise order: C < a-b < a/ < b. A directory is
     * not an object whatever its name, and a symlink to one is. */
    write_object("b.o");
    write_object("C.o");
    write_object("a/z.o");
    write_object("a/c/d.cu.o");
    write_object("a-b.o");
    write_object("dir.o/in.o");
    write_object("a/x.obj");
    write_object("z.libs/001-a b.a");
    write_object("z.libs/000-z.a");
    write_object("a/libs/000-m.a");
    CHECK(symlink("a/z.o", "link.o") == 0);
    /* An output from an earlier run is not an object of this one. */
    write_object("out/device.o");

    const char *one[] = {"--out", "out/device.o", "--device-libs", "z.libs", "--arch", "sm_90",
                         "--device-libs", "a/libs"};
    CHECK(test_run(pc_dlink, compilers, one, sizeof one / sizeof *one) == 0);
    /* The toolkit's path is relative, though it was given absolute. */
    char *nvcc = read_scratch(tmp, "compiler.path");
    CHECK_STRING(nvcc, "../toolkit/bin/nvcc\n");
    free(nvcc);
    char *want = pc_format("-dlink\n--compiler-bindir\n%s\n-Xcompiler\n-fPIC\n-gencode\narch=compute_90,code=sm_90\n"
                           "C.o\na-b.o\na/c/d.cu.o\na/z.o\nb.o\ndir.o/in.o\nlink.o\n"
                           "z.libs/000-z.a\nz.libs/001-a b.a\na/libs/000-m.a\n"
                           "-L../toolkit/lib\n-lcudadevrt\n", compilers->host);
    check_command(tmp, want);
    free(want);
    check_output("out/device.o", compilers->toolkit);
    check_scratch(tmp);

    /* nvcc runs in the working directory, with the environment a compile has. */
    char *cwd = read_scratch(tmp, "compiler.cwd");
    char *want_cwd = pc_format("%s\n", sandbox);
    CHECK_STRING(cwd, want_cwd);
    free(want_cwd);
    free(cwd);
    char *env = read_scratch(tmp, "compiler.env");
    char *path = pc_format("PATH=%s/bin:", compilers->toolkit);
    CHECK(strstr(env, path) != NULL);
    CHECK(strstr(env, "NVCC_APPEND_FLAGS") == NULL);
    free(path);
    free(env);

    const char *two[] = {"--dlto", "--arch", "sm_90", "--arch", "sm_100a", "--out", "out/device.o"};
    CHECK(test_run(pc_dlink, compilers, two, sizeof two / sizeof *two) == 0);
    want = pc_format("-dlink\n--compiler-bindir\n%s\n-Xcompiler\n-fPIC\n-dlto\n-gencode\narch=compute_90,code=sm_90\n"
                     "-gencode\narch=compute_100a,code=sm_100a\n"
                     "C.o\na-b.o\na/c/d.cu.o\na/z.o\nb.o\ndir.o/in.o\nlink.o\n"
                     "-L../toolkit/lib\n-lcudadevrt\n", compilers->host);
    check_command(tmp, want);
    free(want);
    check_output("out/device.o", compilers->toolkit);
}

/* nvcc with a clang host compiler: the same command, and the flag that lets
 * nvcc run a clang newer than those it knows. */
static void test_clang_host(const char *toolkit, const struct test_compilers *clang, const char *tmp) {
    struct test_compilers mixed = *clang;
    mixed.toolkit = (char *)toolkit;
    mixed.device = PC_DEVICE_NVCC_NAME;
    const char *args[] = {"--out", "out/device.o", "--arch", "sm_90"};
    CHECK(test_run(pc_dlink, &mixed, args, sizeof args / sizeof *args) == 0);
    char *want = pc_format("-dlink\n--compiler-bindir\n%s\n-allow-unsupported-compiler\n-Xcompiler\n-fPIC\n"
                           "-gencode\narch=compute_90,code=sm_90\n"
                           "C.o\na-b.o\na/c/d.cu.o\na/z.o\nb.o\ndir.o/in.o\nlink.o\n"
                           "-L../toolkit/lib\n-lcudadevrt\n", clang->host);
    check_command(tmp, want);
    free(want);
}

/* clang links the device code with the host code, later. dlink runs that link
 * once, into an object it throws away, so that an undefined device symbol
 * fails here, then writes an object that holds nothing. */
static void test_clang(const struct test_compilers *clang, const char *tmp) {
    struct {
        const char *args[10];
        size_t len;
        const char *flags;
        const char *libs;
    } cases[] = {
        {{"--out", "out/device.o", "--arch", "sm_90", "--device-libs", "z.libs", "--device-libs", "a/libs"}, 8,
         "--offload-arch=sm_90", " z.libs/000-z.a z.libs/001-a b.a a/libs/000-m.a"},
        {{"--dlto", "--out", "out/device.o", "--arch", "sm_90", "--arch", "sm_100a"}, 7,
         "--offload-arch=sm_90 --offload-arch=sm_100a", ""},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        free(test_log(tmp));
        CHECK(test_run(pc_dlink, clang, cases[i].args, cases[i].len) == 0);
        /* Both outputs are in a directory of dlink's own, under tmp. */
        char *log = test_log(tmp);
        char *output = strstr(log, "/check.o ");
        CHECK(output != NULL);
        while (output[-1] != ' ') {
            output--;
        }
        char *scratch = pc_format("%.*s", (int)(strstr(output, "/check.o ") - output), output);
        char *prefix = pc_format("%s/please_cuda.", tmp);
        CHECK(strncmp(scratch, prefix, strlen(prefix)) == 0);
        char *want = pc_format("c++ -dM -E -x c /dev/null\n"
                               "c++ -r --offload-new-driver -fgpu-rdc%s --cuda-path=%s %s -fPIC -o %s/check.o "
                               "C.o a-b.o a/c/d.cu.o a/z.o b.o dir.o/in.o link.o%s\n"
                               "c++ -c -x c /dev/null -o %s/device_link.o\n",
                               i == 1 ? " -foffload-lto" : "", clang->toolkit, cases[i].flags, scratch,
                               cases[i].libs, scratch);
        CHECK_STRING(log, want);
        free(want);
        free(prefix);
        free(scratch);
        free(log);
        check_output("out/device.o", clang->toolkit);
        check_scratch(tmp);
    }
}

/* Remote execution puts the toolkit and the host compiler below the working
 * directory; the objects they hold (fixture.o, crt1.o) are not ones to
 * link. */
static void test_tools_inside(const struct test_compilers *compilers, const char *tmp, const char *sandbox) {
    CHECK(chdir(sandbox) == 0);
    write_object("pkg/k.cu.o");
    write_object("tools/host/sysroot/usr/lib/crt1.o");
    const struct test_compilers relative = {"./tools/toolkit", PC_DEVICE_NVCC_NAME, "tools/host", "tools/host/bin/c++"};
    const char *args[] = {"--out", "pkg/device.o", "--arch", "sm_90"};
    CHECK(test_run(pc_dlink, &relative, args, sizeof args / sizeof *args) == 0);
    char *want = pc_format("-dlink\n--compiler-bindir\n%s\n-Xcompiler\n-fPIC\n-gencode\narch=compute_90,code=sm_90\n"
                           "pkg/k.cu.o\n-Ltools/toolkit/lib\n-lcudadevrt\n", compilers->host);
    check_command(tmp, want);
    free(want);
    check_output("pkg/device.o", compilers->toolkit);
}

static void check_fails(const struct test_compilers *compilers, const char *const *args, size_t len, int status,
                        const char *message) {
    CHECK(test_run(pc_dlink, compilers, args, len) == status);
    CHECK_STRING(pc_error, message);
}

static void test_usage(const struct test_compilers *compilers) {
    const char *compute[] = {"--out", "u.o", "--arch", "sm_90", "--arch", "compute_90"};
    check_fails(compilers, compute, 6, PC_USAGE, "dlink: device link needs sm_NN archs; got \"compute_90\"");
    const char *bad[] = {"--out", "u.o", "--arch", "sm90"};
    check_fails(compilers, bad, 4, PC_USAGE, "dlink: device link needs sm_NN archs; got \"sm90\"");
    const char *none[] = {"--out", "u.o"};
    check_fails(compilers, none, 2, PC_USAGE, "dlink: no GPU generations (set Archs or archs)");
    const char needs[] = "dlink needs --toolkit, --device-compiler, --host-compiler, --host-root and --out";
    const char *no_out[] = {"--arch", "sm_90"};
    check_fails(compilers, no_out, 2, PC_USAGE, needs);
    char *no_compilers[] = {"--out", "u.o", "--arch", "sm_90", NULL};
    CHECK(pc_dlink(4, no_compilers) == PC_USAGE);
    CHECK_STRING(pc_error, needs);
    const char *unknown[] = {"--bogus", "x"};
    check_fails(compilers, unknown, 2, PC_USAGE, "dlink: unknown flag --bogus");
    const char *no_value[] = {"--dlto", "--device-libs"};
    check_fails(compilers, no_value, 2, PC_USAGE, "dlink: --device-libs needs a value");
    CHECK(!test_exists("u.o"));
}

static void test_failures(const struct test_compilers *nvcc, const struct test_compilers *clang, const char *tmp,
                          const char *dir) {
    char *empty = pc_format("%s/empty", dir);
    CHECK(pc_mkdirs(empty) == 0);
    CHECK(chdir(empty) == 0);
    /* The only .o here is the output, from an earlier run. */
    write_object("device.o");
    const char *args[] = {"--out", "device.o", "--arch", "sm_90"};
    check_fails(nvcc, args, 4, PC_FAILED, "dlink: no objects");
    CHECK(!test_exists("device.o"));

    struct test_compilers missing = *nvcc;
    missing.toolkit = (char *)"nowhere";
    check_fails(&missing, args, 4, PC_FAILED, "dlink: the toolkit nowhere: No such file or directory");

    /* The compiler's own status, and nothing left behind. */
    char *path = pc_format("%s/bin/nvcc", nvcc->toolkit);
    const char nvcc_fails[] = "#!/bin/sh\necho 'nvlink error: Undefined reference' >&2\nexit 4\n";
    test_write(path, nvcc_fails, sizeof nvcc_fails - 1, 0755);
    write_object("k.cu.o");
    write_object("device.o");
    check_fails(nvcc, args, 4, 4, "dlink: nvcc exited with status 4");
    CHECK(!test_exists("device.o"));
    check_scratch(tmp);
    free(path);

    /* clang's check fails, so no empty object takes its place. */
    const char clang_fails[] = "#!/bin/sh\nif [ \"$1\" = -dM ]; then echo '#define __clang__ 1'; exit 0; fi\n"
                               "if [ \"$1\" = -r ]; then exit 6; fi\nexit 0\n";
    test_write(clang->host, clang_fails, sizeof clang_fails - 1, 0755);
    write_object("device.o");
    check_fails(clang, args, 4, 6, "dlink: clang exited with status 6");
    CHECK(!test_exists("device.o"));
    check_scratch(tmp);
    free(empty);
}

int main(void) {
    test_start("dlink_test");
    char *dir = test_scratch();
    char *clang_dir = pc_format("%s/clang", dir);
    struct test_compilers nvcc;
    struct test_compilers clang;
    test_compilers(dir, PC_DEVICE_NVCC_NAME, TEST_GCC_MACROS, &nvcc);
    test_compilers(clang_dir, PC_DEVICE_CLANG_NAME, TEST_CLANG_MACROS, &clang);
    char *tmp = pc_format("%s/tmp", dir);
    CHECK(pc_mkdirs(tmp) == 0);
    CHECK(setenv("TMPDIR", tmp, 1) == 0);
    /* Set in the parent, never passed to a compiler. */
    CHECK(setenv("NVCC_APPEND_FLAGS", "--bogus", 1) == 0);
    char *remote = pc_format("%s/remote", dir);
    char *remote_tools = pc_format("%s/tools", remote);
    struct test_compilers inside;
    test_compilers(remote_tools, PC_DEVICE_NVCC_NAME, TEST_GCC_MACROS, &inside);
    char *sandbox = pc_format("%s/sandbox", dir);
    CHECK(pc_mkdirs(sandbox) == 0);
    CHECK(chdir(sandbox) == 0);
    /* The output's mode does not depend on the umask. */
    umask(077);

    test_command(&nvcc, tmp, sandbox);
    test_clang_host(nvcc.toolkit, &clang, tmp);
    test_clang(&clang, tmp);
    test_usage(&nvcc);
    test_tools_inside(&inside, tmp, remote);
    test_failures(&nvcc, &clang, tmp, dir);

    free(sandbox);
    test_compilers_free(&inside);
    free(remote_tools);
    free(remote);
    free(tmp);
    test_compilers_free(&clang);
    test_compilers_free(&nvcc);
    free(clang_dir);
    free(dir);
    test_passed();
    return 0;
}
