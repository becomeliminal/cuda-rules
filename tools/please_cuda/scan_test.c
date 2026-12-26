/*
 * please_cuda scan: the depfile, normalisation, where each path belongs, and
 * the mirror a scan writes with the fake compilers.
 */
#include "test_support.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void test_depfile(void) {
    /* Continuations (LF and CRLF), "\ " and "\#" escapes, "$$", and a second
     * rule with several prerequisites on one line. */
    const char text[] = "obj: pkg/k.cu ./pkg/a.h \\\n  pkg/b\\ h.h pkg/d$$x.h \\\r\n pkg/hash\\#.h\n"
                        "second: x.h y.h z.h\r\n\n";
    struct pc_list paths = {0};
    CHECK(pc_depfile_parse("pkg/k.cu", text, sizeof text - 1, &paths) == 0);
    char *joined = test_join(&paths);
    CHECK_STRING(joined, "pkg/k.cu\n./pkg/a.h\npkg/b h.h\npkg/d$x.h\npkg/hash#.h\nx.h\ny.h\nz.h\n");
    free(joined);
    pc_list_free(&paths);

    /* A colon not followed by a blank is part of a path. */
    const char colon[] = "obj: a:b.h\n";
    CHECK(pc_depfile_parse("pkg/k.cu", colon, sizeof colon - 1, &paths) == 0);
    joined = test_join(&paths);
    CHECK_STRING(joined, "a:b.h\n");
    free(joined);
    pc_list_free(&paths);

    /* A target with no prerequisites, and the last line without a line break. */
    const char empty[] = "obj:";
    CHECK(pc_depfile_parse("pkg/k.cu", empty, sizeof empty - 1, &paths) == 0);
    CHECK(paths.len == 0);

    const char bad[] = "obj pkg/k.cu\n";
    CHECK(pc_depfile_parse("pkg/k.cu", bad, sizeof bad - 1, &paths) == PC_FAILED);
    CHECK_STRING(pc_error, "pkg/k.cu: the depfile's rule on line 1 has no ':'");
    pc_list_free(&paths);
}

static void check_normalise(const char *path, const char *want) {
    char *got = pc_normalise(path);
    CHECK_STRING(got, want);
    free(got);
}

static void test_normalise(void) {
    check_normalise("/tk/bin/..//include/a.h", "/tk/include/a.h");
    check_normalise("./pkg/a.h", "pkg/a.h");
    check_normalise("pkg/../pkg/./a.h", "pkg/a.h");
    check_normalise("a//b/", "a/b");
    check_normalise("../x.h", "../x.h");
    check_normalise("a/../../x.h", "../x.h");
    check_normalise("../../x.h", "../../x.h");
    check_normalise("/../x.h", "/x.h");
    check_normalise("a/..", ".");
    check_normalise(".", ".");
    check_normalise("/", "/");
}

/* A path of a scan in /sb, with the toolkit and the host compiler in /tk and
 * /host, or both inside the sandbox, as remote execution puts them. */
static void check_place(const char *path, int tools_inside, enum pc_place want, const char *want_relative) {
    enum pc_place place;
    char *relative = NULL;
    CHECK(pc_classify("pkg/k.cu", path, "/sb", tools_inside ? "/sb/tk" : "/tk", tools_inside ? "/sb/host" : "/host",
                      &place, &relative) == 0);
    CHECK(place == want);
    if (want_relative) {
        CHECK_STRING(relative, want_relative);
    } else {
        CHECK(relative == NULL);
    }
    free(relative);
}

static void test_classify(void) {
    check_place("pkg/a.h", 0, PC_INSIDE, "pkg/a.h");
    check_place("./pkg/../pkg/a.h", 0, PC_INSIDE, "pkg/a.h");
    check_place("/sb/pkg/a.h", 0, PC_INSIDE, "pkg/a.h");
    check_place("/sb/./pkg//a.h", 0, PC_INSIDE, "pkg/a.h");
    check_place("/tk/bin/..//include/cuda_runtime.h", 0, PC_TOOLKIT, NULL);
    check_place("/host/lib/clang/23/../23/include/stddef.h", 0, PC_HOST, NULL);
    check_place("/usr/include/stdio.h", 0, PC_OUTSIDE, NULL);
    /* /sbx is not under /sb, nor /hosts under /host. */
    check_place("/sbx/a.h", 0, PC_OUTSIDE, NULL);
    check_place("/hosts/a.h", 0, PC_OUTSIDE, NULL);
    /* A toolkit inside the sandbox is still the toolkit, and the host
     * compiler the host compiler. */
    check_place("/sb/tk/include/a.h", 1, PC_TOOLKIT, NULL);
    check_place("tk/include/a.h", 1, PC_TOOLKIT, NULL);
    check_place("/sb/host/include/a.h", 1, PC_HOST, NULL);
    check_place("host/include/a.h", 1, PC_HOST, NULL);
    check_place("hosts/a.h", 1, PC_INSIDE, "hosts/a.h");

    enum pc_place place;
    char *relative = NULL;
    CHECK(pc_classify("pkg/k.cu", "../x.h", "/sb", "/tk", "/host", &place, &relative) == PC_FAILED);
    CHECK_STRING(pc_error, "pkg/k.cu: ../x.h is outside the sandbox");
    CHECK(pc_classify("pkg/k.cu", "pkg/../../x.h", "/sb", "/tk", "/host", &place, &relative) == PC_FAILED);
    CHECK_STRING(pc_error, "pkg/k.cu: pkg/../../x.h is outside the sandbox");
    CHECK(relative == NULL);
}

static void check_relative(const char *path, const char *want) {
    char *relative = NULL;
    CHECK(pc_relative(path, &relative) == 0);
    CHECK_STRING(relative, want);
    free(relative);
}

/* Paths relative to the working directory, which is <dir>/sandbox. */
static void test_relative(const char *dir) {
    struct {
        const char *path;
        const char *want;
    } cases[] = {
        {"sandbox/bin/c++", "bin/c++"},
        {"sandbox/c++", "c++"},
        {"sandbox", "."},
        {"toolkit", "../toolkit"},
        /* A name that only starts as the sandbox's does is beside it. */
        {"sandboxes/c++", "../sandboxes/c++"},
        {"", ".."},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        char *path = pc_format("%s/%s", dir, cases[i].path);
        check_relative(path, cases[i].want);
        free(path);
    }
    check_relative("./pkg/../bin/c++", "bin/c++");
    check_relative("../toolkit", "../toolkit");
}

/* The sandbox a scan runs in, made under dir; returns its path. */
static char *make_sandbox(const char *dir) {
    char *sandbox = pc_format("%s/sandbox", dir);
    const char *files[][2] = {
        {"pkg/k.cu", "#include \"a.h\"\n"},
        {"pkg/host.cpp", "#include \"a.h\"\nint host;\n"},
        {"pkg/escape.cu", "\n"},
        {"pkg/fail.cu", "\n"},
        {"pkg/a.h", "a\n"},
        {"pkg/b h.h", "b\n"},
        {"pkg/d$x.h", "d\n"},
        {"pkg/extra.h", "extra\n"},
        {"pkg/unused.h", "unused\n"},
        {"pkg/same_as_a.h", "a\n"},
        {"other/same_as_b.h", "b\n"},
        {"other/longer_than_b.h", "bb\n"},
        {"pkg/device_only.h", "device\n"},
        {"toolkit_copy/cuda_runtime.h", "#pragma once\n"},
        {"host_copy/cstdio", "// cstdio\n"},
        {"pkg/headers/sub/y.h", "y\n"},
        {"real/x.h", "real\n"},
        {".please_cuda/argv", "taken\n"},
    };
    for (size_t i = 0; i < sizeof files / sizeof *files; i++) {
        char *path = pc_format("%s/%s", sandbox, files[i][0]);
        test_write(path, files[i][1], strlen(files[i][1]), 0600);
        free(path);
    }
    char *link = pc_format("%s/pkg/link.h", sandbox);
    CHECK(symlink("../real/x.h", link) == 0);
    free(link);
    return sandbox;
}

static int run_scan(const struct test_compilers *compilers, const char *src, const char *const *extra,
                    size_t extra_len) {
    struct pc_list args = {0};
    const char *base[] = {
        "--src", src, "--out", "mirror", "--arch", "sm_90", "--include", "pkg/include", "--define", "A=1",
        "--default-cuda-flags", "-O3 -std=c++17", "--default-cxx-flags", "-O2",
    };
    for (size_t i = 0; i < sizeof base / sizeof *base; i++) {
        pc_list_add(&args, base[i]);
    }
    for (size_t i = 0; i < extra_len; i++) {
        pc_list_add(&args, extra[i]);
    }
    int status = test_run(pc_scan, compilers, (const char *const *)args.items, args.len);
    pc_list_free(&args);
    return status;
}

static char *read_scratch(const char *tmp, const char *name) {
    char *path = pc_format("%s/%s", tmp, name);
    char *text = test_read(path, NULL);
    free(path);
    return text;
}

static void test_scan_cu(const struct test_compilers *compilers, const char *tmp, const char *sandbox) {
    const char *hdrs[] = {"--hdr", "pkg/extra.h", "--hdr", "pkg/link.h", "--hdr", "pkg/headers"};
    CHECK(run_scan(compilers, "pkg/k.cu", hdrs, sizeof hdrs / sizeof *hdrs) == 0);

    /* The compiler is the toolkit's nvcc, run in the sandbox with the
     * compile's arguments and the depfile flags. */
    char *name = read_scratch(tmp, "compiler.name");
    CHECK_STRING(name, "nvcc\n");
    free(name);
    char *cwd = read_scratch(tmp, "compiler.cwd");
    char *want_cwd = pc_format("%s\n", sandbox);
    CHECK_STRING(cwd, want_cwd);
    free(want_cwd);
    free(cwd);
    const char compile_args[] = "-O3\n-std=c++17\n-Xcompiler\n-fPIC\n-gencode\n"
                                "arch=compute_90,code=sm_90\n-Ipkg/include\n-DA=1\n";
    char *args = read_scratch(tmp, "compiler.args");
    char *want_depfile = pc_format("--compiler-bindir\n%s\n%s-M\n-MF\n%s/please_cuda.", compilers->host,
                                   compile_args, tmp);
    CHECK(strncmp(args, want_depfile, strlen(want_depfile)) == 0);
    const char tail[] = "\n-MT\nobj\npkg/k.cu\n";
    CHECK(strlen(args) > strlen(tail) && strcmp(args + strlen(args) - strlen(tail), tail) == 0);
    free(want_depfile);
    free(args);

    /* The mirror holds the source, the sandbox's headers the depfile names,
     * every other file that holds the same bytes as a header it names (the
     * toolkit's among them), every --hdr (a symlink as the file it names, a
     * directory with all it holds), and argv: nothing else. */
    struct pc_list files = {0};
    test_tree("mirror", &files);
    char *listed = test_join(&files);
    CHECK_STRING(listed, ".please_cuda/argv\nother/same_as_b.h\npkg/a.h\npkg/b h.h\npkg/d$x.h\npkg/extra.h\n"
                         "pkg/headers/sub/y.h\npkg/k.cu\npkg/link.h\npkg/same_as_a.h\n"
                         "toolkit_copy/cuda_runtime.h\n");
    free(listed);
    for (size_t i = 0; i < files.len; i++) {
        char *path = pc_format("mirror/%s", files.items[i]);
        struct stat info;
        CHECK(lstat(path, &info) == 0);
        CHECK(S_ISREG(info.st_mode));
        CHECK((info.st_mode & 07777) == 0644);
        free(path);
    }
    pc_list_free(&files);
    struct stat info;
    CHECK(stat("mirror/pkg", &info) == 0 && (info.st_mode & 07777) == 0755);
    char *copied = test_read("mirror/pkg/b h.h", NULL);
    CHECK_STRING(copied, "b\n");
    free(copied);
    copied = test_read("mirror/pkg/link.h", NULL);
    CHECK_STRING(copied, "real\n");
    free(copied);

    /* The token stands for the host compiler, whose own path is nowhere. */
    char *argv = test_read("mirror/.please_cuda/argv", NULL);
    char *want_argv = pc_format("--compiler-bindir\n@HOST@\n%s", compile_args);
    CHECK_STRING(argv, want_argv);
    free(want_argv);
    free(argv);

    /* The depfile is gone. */
    struct pc_list scratch = {0};
    test_tree(tmp, &scratch);
    char *left = test_join(&scratch);
    CHECK_STRING(left, "compiler.args\ncompiler.cwd\ncompiler.env\ncompiler.log\ncompiler.name\ncompiler.path\n");
    free(left);
    pc_list_free(&scratch);
}

static void test_scan_cpp(const struct test_compilers *compilers, const char *tmp) {
    CHECK(run_scan(compilers, "pkg/host.cpp", NULL, 0) == 0);
    char *name = read_scratch(tmp, "compiler.name");
    CHECK_STRING(name, "c++\n");
    free(name);

    /* The token stands for the toolkit in argv, and is replaced in the
     * command the scan runs. */
    const char compile_args[] = "-O2\n-fPIC\n-isystem\n@TOOLKIT@/include\n-Ipkg/include\n-DA=1\n";
    char *argv = test_read("mirror/.please_cuda/argv", NULL);
    CHECK_STRING(argv, compile_args);
    free(argv);
    char *args = read_scratch(tmp, "compiler.args");
    char *want = pc_format("-O2\n-fPIC\n-isystem\n%s/include\n-Ipkg/include\n-DA=1\n-M\n", compilers->toolkit);
    CHECK(strncmp(args, want, strlen(want)) == 0);
    free(want);
    free(args);

    /* The host compiler's own headers are not copied. A file of the sandbox
     * with the bytes of one is, since gcc may have left it out of the
     * depfile. */
    struct pc_list files = {0};
    test_tree("mirror", &files);
    char *listed = test_join(&files);
    CHECK_STRING(listed, ".please_cuda/argv\nhost_copy/cstdio\nother/same_as_b.h\npkg/a.h\npkg/b h.h\npkg/d$x.h\n"
                         "pkg/host.cpp\npkg/same_as_a.h\n");
    free(listed);
    pc_list_free(&files);
}

/* text with each depfile's name, which is new in every run, as <depfile>. */
static char *without_depfiles(const char *text) {
    char *out = pc_strdup("");
    const char *rest = text;
    for (const char *flag = strstr(rest, "-MF "); flag; flag = strstr(rest, "-MF ")) {
        const char *path = flag + strlen("-MF ");
        char *longer = pc_format("%s%.*s<depfile>", out, (int)(path - rest), rest);
        free(out);
        out = longer;
        rest = path + strcspn(path, " ");
    }
    char *whole = pc_format("%s%s", out, rest);
    free(out);
    return whole;
}

/* The fake compiler's runs since the last call were want, one a line. */
static void check_runs(const char *tmp, const char *want) {
    char *log = test_log(tmp);
    char *runs = without_depfiles(log);
    CHECK_STRING(runs, want);
    free(runs);
    free(log);
}

/* clang's depfile names the headers of one pass only, so a .cu is preprocessed
 * for the host and for each GPU generation, and the mirror holds the headers
 * of all of them. cccl is what the toolkit's include/cccl adds to the command,
 * and recorded what it adds to argv: nothing when it has none. */
static void check_scan_clang(const struct test_compilers *compilers, const char *tmp, const char *cccl,
                             const char *recorded) {
    free(test_log(tmp));
    const char *extra[] = {"--arch", "sm_100a"};
    CHECK(run_scan(compilers, "pkg/k.cu", extra, sizeof extra / sizeof *extra) == 0);

    char *args = pc_format("-x cuda --cuda-path=%s%s -O3 -std=c++17 -fPIC --offload-arch=sm_90 "
                           "--no-cuda-include-ptx=sm_90 --offload-arch=sm_100a --no-cuda-include-ptx=sm_100a "
                           "-Wno-unused-command-line-argument -Ipkg/include -DA=1", compilers->toolkit, cccl);
    const char tail[] = "-M -MF <depfile> -MT obj pkg/k.cu";
    char *want = pc_format("c++ -dM -E -x c /dev/null\n"
                           "c++ %s --offload-host-only %s\n"
                           "c++ %s --offload-device-only --no-offload-arch=all --offload-arch=sm_90 %s\n"
                           "c++ %s --offload-device-only --no-offload-arch=all --offload-arch=sm_100a %s\n",
                           args, tail, args, tail, args, tail);
    check_runs(tmp, want);
    free(want);
    free(args);

    CHECK(test_exists("mirror/pkg/device_only.h"));
    char *argv = test_read("mirror/.please_cuda/argv", NULL);
    want = pc_format("-x\ncuda\n--cuda-path=@TOOLKIT@\n%s-O3\n-std=c++17\n-fPIC\n"
                     "--offload-arch=sm_90\n--no-cuda-include-ptx=sm_90\n"
                     "--offload-arch=sm_100a\n--no-cuda-include-ptx=sm_100a\n"
                     "-Wno-unused-command-line-argument\n-Ipkg/include\n-DA=1\n", recorded);
    CHECK_STRING(argv, want);
    free(want);
    free(argv);
}

static void test_scan_clang(const struct test_compilers *compilers, const char *tmp) {
    /* CUDA 12's toolkit has no include/cccl; CUDA 13's has. */
    check_scan_clang(compilers, tmp, "", "");
    char *directory = pc_format("%s/include/cccl", compilers->toolkit);
    CHECK(pc_mkdirs(directory) == 0);
    char *cccl = pc_format(" -idirafter %s", directory);
    check_scan_clang(compilers, tmp, cccl, "-idirafter\n@TOOLKIT@/include/cccl\n");
    free(cccl);
    free(directory);

    /* A .cpp has one pass. */
    CHECK(unlink("mirror/pkg/device_only.h") == 0);
    CHECK(run_scan(compilers, "pkg/host.cpp", NULL, 0) == 0);
    char *want = pc_format("c++ -dM -E -x c /dev/null\n"
                           "c++ -O2 -fPIC -isystem %s/include -Ipkg/include -DA=1 "
                           "-M -MF <depfile> -MT obj pkg/host.cpp\n", compilers->toolkit);
    check_runs(tmp, want);
    free(want);
    CHECK(!test_exists("mirror/pkg/device_only.h"));
}

/* Remote execution puts the toolkit and the host compiler below the working
 * directory. Nothing of theirs is copied: no header the depfile names, and no
 * file with the bytes of one. */
static void test_scan_tools_inside(const char *sandbox) {
    char *dir = pc_format("%s/tools", sandbox);
    struct test_compilers inside;
    test_compilers(dir, PC_DEVICE_NVCC_NAME, TEST_GCC_MACROS, &inside);
    test_write("tools/host/lib/same_as_a.h", "a\n", 2, 0644);
    test_write("tools/toolkit/lib/same_as_a.h", "a\n", 2, 0644);
    const char *sources[] = {"pkg/k.cu", "pkg/host.cpp"};
    for (size_t i = 0; i < sizeof sources / sizeof *sources; i++) {
        CHECK(run_scan(&inside, sources[i], NULL, 0) == 0);
        CHECK(test_exists("mirror/pkg/same_as_a.h"));
        CHECK(!test_exists("mirror/tools"));
    }
    const char *hdr[] = {"--hdr", "tools/host/include/cstdio"};
    CHECK(run_scan(&inside, "pkg/k.cu", hdr, 2) == PC_FAILED);
    CHECK_STRING(pc_error, "pkg/k.cu: tools/host/include/cstdio is in the host compiler's directory");
    test_compilers_free(&inside);
    free(dir);
}

/* --rdc and --dlto take no value, wherever they stand among the flags. */
static void test_scan_rdc(const struct test_compilers *compilers) {
    const char *rdc[] = {"--rdc", "--define", "B"};
    CHECK(run_scan(compilers, "pkg/k.cu", rdc, sizeof rdc / sizeof *rdc) == 0);
    char *argv = test_read("mirror/.please_cuda/argv", NULL);
    CHECK_STRING(argv, "--compiler-bindir\n@HOST@\n-O3\n-std=c++17\n-Xcompiler\n-fPIC\n"
                       "-gencode\narch=compute_90,code=sm_90\n-rdc=true\n"
                       "-Ipkg/include\n-DA=1\n-DB\n");
    free(argv);
    const char *dlto[] = {"--dlto", "--define", "B", "--rdc"};
    CHECK(run_scan(compilers, "pkg/k.cu", dlto, sizeof dlto / sizeof *dlto) == 0);
    argv = test_read("mirror/.please_cuda/argv", NULL);
    CHECK_STRING(argv, "--compiler-bindir\n@HOST@\n-O3\n-std=c++17\n-Xcompiler\n-fPIC\n"
                       "-gencode\narch=compute_90,code=lto_90\n-rdc=true\n"
                       "-Ipkg/include\n-DA=1\n-DB\n");
    free(argv);
}

/* --torch gives nvcc torch's flags, after the GPU generations and before the
 * include directories, so a target's own flags can undo one. A .cpp gets
 * none. */
static void test_scan_torch(const struct test_compilers *compilers) {
    const char *flags[] = {"--torch", "--cuda-flag", "-U__CUDA_NO_HALF_OPERATORS__"};
    CHECK(run_scan(compilers, "pkg/k.cu", flags, sizeof flags / sizeof *flags) == 0);
    char *argv = test_read("mirror/.please_cuda/argv", NULL);
    CHECK_STRING(argv, "--compiler-bindir\n@HOST@\n-O3\n-std=c++17\n-Xcompiler\n-fPIC\n-gencode\n"
                       "arch=compute_90,code=sm_90\n"
                       "-D__CUDA_NO_HALF_OPERATORS__\n-D__CUDA_NO_HALF_CONVERSIONS__\n"
                       "-D__CUDA_NO_BFLOAT16_CONVERSIONS__\n-D__CUDA_NO_HALF2_OPERATORS__\n"
                       "--expt-relaxed-constexpr\n"
                       "-Ipkg/include\n-DA=1\n-U__CUDA_NO_HALF_OPERATORS__\n");
    free(argv);

    CHECK(run_scan(compilers, "pkg/host.cpp", flags, 1) == 0);
    argv = test_read("mirror/.please_cuda/argv", NULL);
    CHECK_STRING(argv, "-O2\n-fPIC\n-isystem\n@TOOLKIT@/include\n-Ipkg/include\n-DA=1\n");
    free(argv);
}

static void check_fails(const struct test_compilers *compilers, const char *src, const char *const *extra, size_t extra_len,
                        int status, const char *message) {
    CHECK(run_scan(compilers, src, extra, extra_len) == status);
    if (message) {
        CHECK_STRING(pc_error, message);
    }
}

static void test_scan_failures(const struct test_compilers *compilers, const char *dir) {
    /* The preprocessor's own status. */
    check_fails(compilers, "pkg/fail.cu", NULL, 0, 3, "pkg/fail.cu: the preprocessor exited with status 3");
    check_fails(compilers, "pkg/escape.cu", NULL, 0, PC_FAILED, "pkg/escape.cu: ../outside.h is outside the sandbox");

    const char *above[] = {"--hdr", "../x.h"};
    check_fails(compilers, "pkg/k.cu", above, 2, PC_FAILED, "pkg/k.cu: ../x.h is outside the sandbox");
    char *outside = pc_format("%s/x.h", dir);
    const char *absolute[] = {"--hdr", outside};
    char *message = pc_format("pkg/k.cu: %s is outside the sandbox", outside);
    check_fails(compilers, "pkg/k.cu", absolute, 2, PC_FAILED, message);
    free(message);
    free(outside);
    const char *missing[] = {"--hdr", "pkg/missing.h"};
    check_fails(compilers, "pkg/k.cu", missing, 2, PC_FAILED, "cannot copy pkg/missing.h: No such file or directory");
    const char *collides[] = {"--hdr", ".please_cuda/argv"};
    check_fails(compilers, "pkg/k.cu", collides, 2, PC_FAILED,
                "pkg/k.cu: .please_cuda/argv collides with the mirror's own .please_cuda directory");

    const char *include[] = {"--include", "/abs"};
    check_fails(compilers, "pkg/k.cu", include, 2, PC_USAGE,
                "pkg/k.cu: include directory /abs is absolute; give it relative to the sandbox");
    const char *unknown[] = {"--bogus", "x"};
    check_fails(compilers, "pkg/k.cu", unknown, 2, PC_USAGE, "scan: unknown flag --bogus");
    const char *no_value[] = {"--hdr"};
    check_fails(compilers, "pkg/k.cu", no_value, 1, PC_USAGE, "scan: --hdr needs a value");
    check_fails(compilers, "pkg/k.c", NULL, 0, PC_USAGE, "pkg/k.c: not a .cu or .cpp source");
    const char *dlto[] = {"--dlto"};
    check_fails(compilers, "pkg/k.cu", dlto, 1, PC_USAGE, "pkg/k.cu: dlto needs rdc");
    char *no_compilers[] = {"--src", "pkg/k.cu", NULL};
    CHECK(pc_scan(2, no_compilers) == PC_USAGE);
    CHECK_STRING(pc_error, "scan needs --toolkit, --device-compiler, --host-compiler, --host-root, --src, --out, "
                           "--default-cuda-flags and --default-cxx-flags");
}

int main(void) {
    test_start("scan_test");
    test_depfile();
    test_normalise();
    test_classify();

    char *dir = test_scratch();
    char *clang_dir = pc_format("%s/clang", dir);
    struct test_compilers nvcc;
    struct test_compilers clang;
    test_compilers(dir, PC_DEVICE_NVCC_NAME, TEST_GCC_MACROS, &nvcc);
    test_compilers(clang_dir, PC_DEVICE_CLANG_NAME, TEST_CLANG_MACROS, &clang);
    char *sandbox = make_sandbox(dir);
    char *tmp = pc_format("%s/tmp", dir);
    CHECK(pc_mkdirs(tmp) == 0);
    CHECK(setenv("TMPDIR", tmp, 1) == 0);
    CHECK(chdir(sandbox) == 0);
    /* The mirror's modes do not depend on the umask. */
    umask(077);

    test_relative(dir);
    test_scan_cu(&nvcc, tmp, sandbox);
    CHECK(rename("mirror", "../mirror_cu") == 0);
    test_scan_cpp(&nvcc, tmp);
    test_scan_rdc(&nvcc);
    test_scan_torch(&nvcc);
    test_scan_clang(&clang, tmp);
    test_scan_failures(&nvcc, dir);
    test_scan_tools_inside(sandbox);

    free(tmp);
    free(sandbox);
    test_compilers_free(&clang);
    test_compilers_free(&nvcc);
    free(clang_dir);
    free(dir);
    test_passed();
    return 0;
}
