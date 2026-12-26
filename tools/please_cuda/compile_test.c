/*
 * please_cuda compile: the compiler command for .cu and .cpp with each pair of
 * compilers, GPU generation checks, finding the compilers, their environment,
 * the seed for generated names, and a compile run in a mirror with the fake
 * compilers.
 */
#include "test_support.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* The pairs of compilers. Only what a command depends on is set. */
static const struct pc_toolchain NVCC_GCC = {.device_compiler = PC_DEVICE_NVCC, .host_family = PC_HOST_GCC};
static const struct pc_toolchain NVCC_CLANG = {.device_compiler = PC_DEVICE_NVCC, .host_family = PC_HOST_CLANG};
static const struct pc_toolchain CLANG_CLANG = {.device_compiler = PC_DEVICE_CLANG, .host_family = PC_HOST_CLANG};
/* clang with a toolkit that has include/cccl. */
static const struct pc_toolchain CLANG_CCCL = {
    .device_compiler = PC_DEVICE_CLANG, .host_family = PC_HOST_CLANG, .cccl = 1};

/* The flags every case below starts from. */
static struct pc_flags sample_flags(void) {
    struct pc_flags flags = {0};
    pc_list_add(&flags.archs, "sm_90");
    pc_list_add(&flags.archs, "compute_90");
    pc_list_add(&flags.includes, "pkg/include");
    pc_list_add(&flags.includes, "pkg/more");
    pc_list_add(&flags.isystems, "third/inc");
    pc_list_add(&flags.defines, "A=1");
    pc_list_add(&flags.defines, "B");
    pc_list_add(&flags.cuda_flags, "--use_fast_math");
    pc_list_add(&flags.cxx_flags, "-Wshadow");
    flags.default_cuda_flags = " -O3\t-std=c++17 ";
    flags.default_cxx_flags = "-O2 -std=c++17";
    return flags;
}

static void free_flags(struct pc_flags *flags) {
    pc_list_free(&flags->archs);
    pc_list_free(&flags->includes);
    pc_list_free(&flags->isystems);
    pc_list_free(&flags->defines);
    pc_list_free(&flags->cuda_flags);
    pc_list_free(&flags->cxx_flags);
}

static void check_args(const char *src, enum pc_language language, const struct pc_flags *flags,
                       const struct pc_toolchain *toolchain, const char *want) {
    struct pc_list args = {0};
    CHECK(pc_compiler_args(src, language, flags, toolchain, &args) == 0);
    char *joined = test_join(&args);
    CHECK_STRING(joined, want);
    free(joined);
    pc_list_free(&args);
}

/* The arguments are refused as wrong usage, with message. */
static void check_refused(const struct pc_flags *flags, const struct pc_toolchain *toolchain, const char *message) {
    struct pc_list args = {0};
    CHECK(pc_compiler_args("pkg/k.cu", PC_CUDA, flags, toolchain, &args) == PC_USAGE);
    CHECK_STRING(pc_error, message);
    pc_list_free(&args);
}

/* A .cpp source has the same arguments whatever the pair is. */
static void check_cpp_args(const struct pc_flags *flags, const char *want) {
    check_args("pkg/host.cpp", PC_CXX, flags, &NVCC_GCC, want);
    check_args("pkg/host.cpp", PC_CXX, flags, &NVCC_CLANG, want);
    check_args("pkg/host.cpp", PC_CXX, flags, &CLANG_CLANG, want);
    check_args("pkg/host.cpp", PC_CXX, flags, &CLANG_CCCL, want);
}

static void test_command_order(void) {
    struct pc_flags flags = sample_flags();
    check_args("k.cu", PC_CUDA, &flags, &NVCC_GCC,
               "--compiler-bindir\n@HOST@\n-O3\n-std=c++17\n-Xcompiler\n-fPIC\n"
               "-gencode\narch=compute_90,code=sm_90\n-gencode\narch=compute_90,code=compute_90\n"
               "-Ipkg/include\n-Ipkg/more\n-isystem\nthird/inc\n-DA=1\n-DB\n--use_fast_math\n");
    /* nvcc is told to accept a clang newer than those it knows, and only a
     * clang. */
    check_args("k.cu", PC_CUDA, &flags, &NVCC_CLANG,
               "--compiler-bindir\n@HOST@\n-allow-unsupported-compiler\n-O3\n-std=c++17\n-Xcompiler\n-fPIC\n"
               "-gencode\narch=compute_90,code=sm_90\n-gencode\narch=compute_90,code=compute_90\n"
               "-Ipkg/include\n-Ipkg/more\n-isystem\nthird/inc\n-DA=1\n-DB\n--use_fast_math\n");
    const char want_cpp[] = "-O2\n-std=c++17\n-fPIC\n-isystem\n@TOOLKIT@/include\n"
                            "-Ipkg/include\n-Ipkg/more\n-isystem\nthird/inc\n-DA=1\n-DB\n-Wshadow\n";
    check_cpp_args(&flags, want_cpp);

    /* sm_90a keeps its suffix in both halves. */
    pc_list_free(&flags.archs);
    pc_list_add(&flags.archs, "sm_90a");
    check_args("k.cu", PC_CUDA, &flags, &NVCC_GCC,
               "--compiler-bindir\n@HOST@\n-O3\n-std=c++17\n-Xcompiler\n-fPIC\n"
               "-gencode\narch=compute_90a,code=sm_90a\n"
               "-Ipkg/include\n-Ipkg/more\n-isystem\nthird/inc\n-DA=1\n-DB\n--use_fast_math\n");

    /* clang compiles both halves, for each GPU generation, and looks for
     * CCCL's headers where CUDA 13 keeps them, when the toolkit has them
     * there. */
    pc_list_add(&flags.archs, "sm_100");
    check_args("k.cu", PC_CUDA, &flags, &CLANG_CLANG,
               "-x\ncuda\n--cuda-path=@TOOLKIT@\n-O3\n-std=c++17\n-fPIC\n"
               "--offload-arch=sm_90a\n--no-cuda-include-ptx=sm_90a\n"
               "--offload-arch=sm_100\n--no-cuda-include-ptx=sm_100\n-Wno-unused-command-line-argument\n"
               "-Ipkg/include\n-Ipkg/more\n-isystem\nthird/inc\n-DA=1\n-DB\n--use_fast_math\n");
    check_args("k.cu", PC_CUDA, &flags, &CLANG_CCCL,
               "-x\ncuda\n--cuda-path=@TOOLKIT@\n-idirafter\n@TOOLKIT@/include/cccl\n-O3\n-std=c++17\n-fPIC\n"
               "--offload-arch=sm_90a\n--no-cuda-include-ptx=sm_90a\n"
               "--offload-arch=sm_100\n--no-cuda-include-ptx=sm_100\n-Wno-unused-command-line-argument\n"
               "-Ipkg/include\n-Ipkg/more\n-isystem\nthird/inc\n-DA=1\n-DB\n--use_fast_math\n");

    /* A .cpp source ignores --arch, even a bad one, and an absent one. */
    pc_list_add(&flags.archs, "gfx90a");
    check_cpp_args(&flags, want_cpp);
    pc_list_free(&flags.archs);
    check_cpp_args(&flags, want_cpp);
    free_flags(&flags);
}

static void test_relocatable(void) {
    struct pc_flags flags = {0};
    pc_list_add(&flags.archs, "sm_90");
    pc_list_add(&flags.archs, "sm_100a");
    pc_list_add(&flags.includes, "pkg/include");
    flags.default_cuda_flags = "-O3";
    flags.default_cxx_flags = "-O2";
    const char want_cpp[] = "-O2\n-fPIC\n-isystem\n@TOOLKIT@/include\n-Ipkg/include\n";

    flags.rdc = 1;
    check_args("pkg/k.cu", PC_CUDA, &flags, &NVCC_GCC,
               "--compiler-bindir\n@HOST@\n-O3\n-Xcompiler\n-fPIC\n"
               "-gencode\narch=compute_90,code=sm_90\n-gencode\narch=compute_100a,code=sm_100a\n-rdc=true\n"
               "-Ipkg/include\n");
    check_args("pkg/k.cu", PC_CUDA, &flags, &CLANG_CLANG,
               "-x\ncuda\n--cuda-path=@TOOLKIT@\n-O3\n-fPIC\n"
               "--offload-arch=sm_90\n--no-cuda-include-ptx=sm_90\n"
               "--offload-arch=sm_100a\n--no-cuda-include-ptx=sm_100a\n-Wno-unused-command-line-argument\n"
               "-fgpu-rdc\n--offload-new-driver\n-Ipkg/include\n");

    flags.dlto = 1;
    check_args("pkg/k.cu", PC_CUDA, &flags, &NVCC_GCC,
               "--compiler-bindir\n@HOST@\n-O3\n-Xcompiler\n-fPIC\n"
               "-gencode\narch=compute_90,code=lto_90\n-gencode\narch=compute_100a,code=lto_100a\n-rdc=true\n"
               "-Ipkg/include\n");
    check_args("pkg/k.cu", PC_CUDA, &flags, &CLANG_CLANG,
               "-x\ncuda\n--cuda-path=@TOOLKIT@\n-O3\n-fPIC\n"
               "--offload-arch=sm_90\n--no-cuda-include-ptx=sm_90\n"
               "--offload-arch=sm_100a\n--no-cuda-include-ptx=sm_100a\n-Wno-unused-command-line-argument\n"
               "-fgpu-rdc\n--offload-new-driver\n-foffload-lto\n-Ipkg/include\n");
    check_cpp_args(&flags, want_cpp);

    flags.rdc = 0;
    check_refused(&flags, &NVCC_GCC, "pkg/k.cu: dlto needs rdc");
    check_refused(&flags, &CLANG_CLANG, "pkg/k.cu: dlto needs rdc");
    check_cpp_args(&flags, want_cpp);

    flags.rdc = 1;
    pc_list_add(&flags.archs, "compute_90");
    check_refused(&flags, &NVCC_GCC, "pkg/k.cu: dlto needs sm_NN archs; \"compute_90\" ships PTX only");
    check_refused(&flags, &CLANG_CLANG,
                  "pkg/k.cu: clang compiles machine code per arch; \"compute_90\" is nvcc only");
    check_cpp_args(&flags, want_cpp);
    free_flags(&flags);
}

/* The defines torch's nvcc flags hold, one a line. */
#define TORCH_DEFINES                                                  \
    "-D__CUDA_NO_HALF_OPERATORS__\n-D__CUDA_NO_HALF_CONVERSIONS__\n" \
    "-D__CUDA_NO_BFLOAT16_CONVERSIONS__\n-D__CUDA_NO_HALF2_OPERATORS__\n"

/* torch's defines go to both device compilers, and --expt-relaxed-constexpr,
 * which is an nvcc flag, to nvcc only. */
static void test_torch(void) {
    struct pc_flags flags = {0};
    pc_list_add(&flags.archs, "sm_90");
    pc_list_add(&flags.includes, "pkg/include");
    flags.default_cuda_flags = "-O3";
    flags.default_cxx_flags = "-O2";
    flags.torch = 1;
    check_args("pkg/k.cu", PC_CUDA, &flags, &NVCC_GCC,
               "--compiler-bindir\n@HOST@\n-O3\n-Xcompiler\n-fPIC\n-gencode\narch=compute_90,code=sm_90\n"
               TORCH_DEFINES "--expt-relaxed-constexpr\n-Ipkg/include\n");
    check_args("pkg/k.cu", PC_CUDA, &flags, &CLANG_CLANG,
               "-x\ncuda\n--cuda-path=@TOOLKIT@\n-O3\n-fPIC\n--offload-arch=sm_90\n--no-cuda-include-ptx=sm_90\n"
               "-Wno-unused-command-line-argument\n" TORCH_DEFINES "-Ipkg/include\n");
    check_cpp_args(&flags, "-O2\n-fPIC\n-isystem\n@TOOLKIT@/include\n-Ipkg/include\n");
    free_flags(&flags);
}

static void test_archs(void) {
    const char *good[] = {"sm_90", "sm_90a", "compute_90", "compute_100f", "sm_8"};
    for (size_t i = 0; i < sizeof good / sizeof *good; i++) {
        CHECK(pc_valid_arch(good[i]));
    }
    const char *bad[] = {"sm90", "sm_", "sm_a", "sm_90ab", "sm_90A", "gfx90a", "compute_", "lto_90", ""};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        CHECK(!pc_valid_arch(bad[i]));
    }

    struct pc_flags flags = sample_flags();
    pc_list_free(&flags.archs);
    check_refused(&flags, &NVCC_GCC, "pkg/k.cu: no GPU generations (set Archs or archs)");
    check_refused(&flags, &CLANG_CLANG, "pkg/k.cu: no GPU generations (set Archs or archs)");
    pc_list_add(&flags.archs, "sm_90");
    pc_list_add(&flags.archs, "sm90");
    check_refused(&flags, &NVCC_GCC, "pkg/k.cu: bad arch \"sm90\"");
    check_refused(&flags, &CLANG_CLANG, "pkg/k.cu: bad arch \"sm90\"");
    /* clang writes machine code only. */
    pc_list_free(&flags.archs);
    pc_list_add(&flags.archs, "compute_90");
    check_refused(&flags, &CLANG_CLANG,
                  "pkg/k.cu: clang compiles machine code per arch; \"compute_90\" is nvcc only");
    free_flags(&flags);
}

/* The variables a compiler never sees, whatever the parent has. */
static const char *const FORBIDDEN[] = {
    "CUDA_HOME",  "CUDA_PATH", "NVCC_PREPEND_FLAGS", "NVCC_APPEND_FLAGS", "NVCC_CCBIN",
    "CPATH",      "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "LIBRARY_PATH",
};

static void test_environment(void) {
    for (size_t i = 0; i < sizeof FORBIDDEN / sizeof *FORBIDDEN; i++) {
        CHECK(setenv(FORBIDDEN[i], "/nonexistent", 1) == 0);
    }
    char *saved_path = pc_strdup(getenv("PATH"));
    char *saved_tmp = getenv("TMPDIR") ? pc_strdup(getenv("TMPDIR")) : NULL;
    CHECK(setenv("PATH", "/usr/bin:/bin", 1) == 0);
    CHECK(setenv("TMPDIR", "/scratch", 1) == 0);

    struct pc_list env = {0};
    pc_environment("/tk", &env);
    char *joined = test_join(&env);
    CHECK_STRING(joined, "PATH=/tk/bin:/usr/bin:/bin\nTMPDIR=/scratch\nPWD=/proc/self/cwd\n");
    free(joined);
    pc_list_free(&env);

    CHECK(unsetenv("TMPDIR") == 0);
    pc_environment("/tk", &env);
    joined = test_join(&env);
    CHECK_STRING(joined, "PATH=/tk/bin:/usr/bin:/bin\nPWD=/proc/self/cwd\n");
    free(joined);
    pc_list_free(&env);

    CHECK(unsetenv("PATH") == 0);
    /* Every compiler is run by its path, so none is needed here. */
    pc_environment("/tk", &env);
    joined = test_join(&env);
    CHECK_STRING(joined, "PATH=/tk/bin\nPWD=/proc/self/cwd\n");
    free(joined);
    pc_list_free(&env);

    CHECK(setenv("PATH", saved_path, 1) == 0);
    if (saved_tmp) {
        CHECK(setenv("TMPDIR", saved_tmp, 1) == 0);
    }
    free(saved_tmp);
    free(saved_path);
}

/* pc_toolchain_open refuses flags with status and message. */
static void check_not_opened(const struct pc_toolchain_flags *flags, int status, const char *message) {
    struct pc_toolchain toolchain = {0};
    CHECK(pc_toolchain_open("pkg/k.cu", flags, &toolchain) == status);
    CHECK_STRING(pc_error, message);
    pc_toolchain_free(&toolchain);
}

/* A host compiler that is the shell script text, at dir/name. */
static char *write_host(const char *dir, const char *name, const char *text) {
    char *path = pc_format("%s/%s", dir, name);
    test_write(path, text, strlen(text), 0755);
    return path;
}

/* Which compilers the flags name, and which are refused. */
static void test_toolchain(const char *dir, const char *tmp) {
    char *gcc_dir = pc_format("%s/toolchain_gcc", dir);
    char *clang_dir = pc_format("%s/toolchain_clang", dir);
    struct test_compilers gcc;
    struct test_compilers clang;
    test_compilers(gcc_dir, PC_DEVICE_NVCC_NAME, TEST_GCC_MACROS, &gcc);
    test_compilers(clang_dir, PC_DEVICE_CLANG_NAME, TEST_CLANG_MACROS, &clang);

    /* The host compiler is asked once, and one that is a symlink is run by the
     * name it was given: clang++ is clang under another name. */
    char *link = pc_format("%s/bin/linked", clang.host_root);
    CHECK(symlink("c++", link) == 0);
    struct pc_toolchain_flags flags = {clang.toolkit, PC_DEVICE_CLANG_NAME, link, clang.host_root};
    struct pc_toolchain toolchain = {0};
    free(test_log(tmp));
    CHECK(pc_toolchain_open("pkg/k.cu", &flags, &toolchain) == 0);
    char *log = test_log(tmp);
    CHECK_STRING(log, "linked -dM -E -x c /dev/null\n");
    free(log);
    CHECK(toolchain.device_compiler == PC_DEVICE_CLANG && toolchain.host_family == PC_HOST_CLANG);
    CHECK_STRING(toolchain.host_compiler, link);
    CHECK_STRING(toolchain.host_root, clang.host_root);
    CHECK(!toolchain.cccl);
    char *compiler = pc_compiler(PC_CUDA, &toolchain);
    CHECK_STRING(compiler, link);
    free(compiler);
    /* Both tokens are replaced, wherever they stand and however often. */
    char *replaced = pc_substitute("a@HOST@b@TOOLKIT@/c@HOST@", &toolchain);
    char *want = pc_format("a%sb%s/c%s", link, clang.toolkit, link);
    CHECK_STRING(replaced, want);
    free(want);
    free(replaced);
    pc_toolchain_free(&toolchain);

    /* nvcc takes either host compiler. */
    char *cccl = pc_format("%s/include/cccl", gcc.toolkit);
    CHECK(pc_mkdirs(cccl) == 0);
    struct pc_toolchain_flags nvcc = {gcc.toolkit, PC_DEVICE_NVCC_NAME, gcc.host, gcc.host_root};
    toolchain = (struct pc_toolchain){0};
    CHECK(pc_toolchain_open("pkg/k.cu", &nvcc, &toolchain) == 0);
    CHECK(toolchain.device_compiler == PC_DEVICE_NVCC && toolchain.host_family == PC_HOST_GCC);
    CHECK(toolchain.cccl);
    pc_toolchain_free(&toolchain);
    nvcc.host_compiler = clang.host;
    toolchain = (struct pc_toolchain){0};
    CHECK(pc_toolchain_open("pkg/k.cu", &nvcc, &toolchain) == 0);
    CHECK(toolchain.device_compiler == PC_DEVICE_NVCC && toolchain.host_family == PC_HOST_CLANG);
    pc_toolchain_free(&toolchain);

    /* clang needs a clang. */
    struct pc_toolchain_flags bad = {gcc.toolkit, PC_DEVICE_CLANG_NAME, gcc.host, gcc.host_root};
    char *message = pc_format("pkg/k.cu: DeviceCompiler clang needs a clang HostCompiler; %s is gcc 14", gcc.host);
    check_not_opened(&bad, PC_USAGE, message);
    free(message);
    bad.device_compiler = "icx";
    check_not_opened(&bad, PC_USAGE, "pkg/k.cu: DeviceCompiler is nvcc or clang, not \"icx\"");
    bad.device_compiler = PC_DEVICE_NVCC_NAME;

    char *neither = write_host(dir, "neither", "#!/bin/sh\necho '#define __TINYC__ 928'\n");
    bad.host_compiler = neither;
    message = pc_format("%s is neither gcc nor clang", neither);
    check_not_opened(&bad, PC_USAGE, message);
    free(message);
    char *broken = write_host(dir, "broken", "#!/bin/sh\nexit 5\n");
    bad.host_compiler = broken;
    message = pc_format("pkg/k.cu: %s exited with status 5 when asked for its macros", broken);
    check_not_opened(&bad, 5, message);
    free(message);

    bad.host_compiler = "nowhere/c++";
    check_not_opened(&bad, PC_FAILED, "pkg/k.cu: the host compiler nowhere/c++: No such file or directory");
    bad.host_root = "nowhere";
    check_not_opened(&bad, PC_FAILED, "pkg/k.cu: the host compiler's directory nowhere: No such file or directory");
    bad.toolkit = "nowhere/toolkit";
    check_not_opened(&bad, PC_FAILED, "pkg/k.cu: the toolkit nowhere/toolkit: No such file or directory");

    free(broken);
    free(neither);
    free(cccl);
    free(link);
    test_compilers_free(&clang);
    test_compilers_free(&gcc);
    free(clang_dir);
    free(gcc_dir);
}

static int scan(const struct test_compilers *compilers, const char *src, const char *mirror, int with_arch) {
    const char *args[] = {"--src", src, "--out", mirror, "--default-cuda-flags", "-O3",
                          "--default-cxx-flags", "-O2", "--arch", "sm_90"};
    size_t len = sizeof args / sizeof *args;
    return test_run(pc_scan, compilers, args, with_arch ? len : len - 2);
}

static char *read_scratch(const char *tmp, const char *name) {
    char *path = pc_format("%s/%s", tmp, name);
    char *text = test_read(path, NULL);
    free(path);
    return text;
}

/* Whether the file at path holds text. */
static int has_text(const char *path, const char *text) {
    size_t len = 0;
    char *bytes = test_read(path, &len);
    size_t text_len = strlen(text);
    int found = 0;
    for (size_t i = 0; i + text_len <= len && !found; i++) {
        found = memcmp(bytes + i, text, text_len) == 0;
    }
    free(bytes);
    return found;
}

static void check_environment(const char *tmp, const char *toolkit) {
    char *env = read_scratch(tmp, "compiler.env");
    for (size_t i = 0; i < sizeof FORBIDDEN / sizeof *FORBIDDEN; i++) {
        char *line = pc_format("%s=", FORBIDDEN[i]);
        CHECK(strncmp(env, line, strlen(line)) != 0);
        char *inner = pc_format("\n%s", line);
        CHECK(strstr(env, inner) == NULL);
        free(inner);
        free(line);
    }
    char *path = pc_format("\nPATH=%s/bin:", toolkit);
    char *first = pc_format("PATH=%s/bin:", toolkit);
    CHECK(strstr(env, path) != NULL || strncmp(env, first, strlen(first)) == 0);
    free(first);
    free(path);
    free(env);
}

/* The first line of the table nvcc 13.2 writes for --time. */
#define TIME_HEADER \
    "source file name , phase name , phase input files , phase output file , arch , tool, metric , unit\n"

static void test_compile_cu(const struct test_compilers *compilers, const char *tmp, const char *dir) {
    CHECK(scan(compilers, "pkg/k.cu", "mirror_cu", 1) == 0);
    char *out = pc_format("%s/out/k.cu.o", dir);
    char *time = pc_format("%s/out/k.cu.time.csv", dir);
    /* Relative outputs are made absolute, so they hold from inside the
     * mirror; a time file from an earlier run is replaced, not appended to. */
    test_write(time, "stale\n", 6, 0644);
    const char *args[] = {"--mirror", "mirror_cu", "--src", "pkg/k.cu", "--out", "../out/k.cu.o",
                          "--time", "../out/k.cu.time.csv"};
    CHECK(test_run(pc_compile, compilers, args, sizeof args / sizeof *args) == 0);

    /* nvcc by path, in the mirror, the recorded arguments, the seed and the
     * source's path for cudafe++, then --time, the source and the absolute
     * output. */
    char *name = read_scratch(tmp, "compiler.name");
    CHECK_STRING(name, "nvcc\n");
    free(name);
    char *cwd = read_scratch(tmp, "compiler.cwd");
    char *want_cwd = pc_format("%s/sandbox/mirror_cu\n", dir);
    CHECK_STRING(cwd, want_cwd);
    free(want_cwd);
    free(cwd);
    char *recorded = read_scratch(tmp, "compiler.args");
    char *want = pc_format("--compiler-bindir\n%s\n-O3\n-Xcompiler\n-fPIC\n-gencode\narch=compute_90,code=sm_90\n"
                           "-frandom-seed=0x27af0bcb\n-Xcudafe\n--orig_src_path_name=pkg/k.cu\n"
                           "--time\n%s\n-c\npkg/k.cu\n-o\n%s\n",
                           compilers->host, time, out);
    CHECK_STRING(recorded, want);
    free(want);
    free(recorded);
    check_environment(tmp, compilers->toolkit);

    /* The process id is zeroed in the object's tmpxft_ name and in its
     * initialiser function's name, and is left nowhere else. */
    CHECK(has_text(out, "tmpxft_00000000_00000000-6_vector_add.cudafe1.cpp"));
    CHECK(has_text(out, "_GLOBAL__sub_I_tmpxft_00000000_00000000_6_vector_add.cudafe1.cpp"));
    CHECK(!has_text(out, "0001091e"));
    char *table = test_read(time, NULL);
    CHECK_STRING(table, TIME_HEADER "k.cu , cudafe++ , k.cpp4.ii  , k.cudafe1.cpp , compute_90 , nvcc , 118.9090 , ms\n");
    free(table);
    free(time);
    free(out);
}

/* cudafe++ gets the source's path with every character but A-Z, a-z, 0-9 and
 * _ . / + - written as %XX: nvcc would split it at a space or a comma, and two
 * paths that differ must stay so. The compiler gets the source as it is. */
static void test_odd_path(const struct test_compilers *compilers, const char *tmp, const char *dir) {
    const char src[] = "a dir, 100%/k.cu";
    CHECK(scan(compilers, src, "mirror_odd", 1) == 0);
    char *out = pc_format("%s/out/odd.o", dir);
    const char *args[] = {"--mirror", "mirror_odd", "--src", src, "--out", out};
    CHECK(test_run(pc_compile, compilers, args, sizeof args / sizeof *args) == 0);
    char *recorded = read_scratch(tmp, "compiler.args");
    char *want = pc_format("--compiler-bindir\n%s\n-O3\n-Xcompiler\n-fPIC\n-gencode\narch=compute_90,code=sm_90\n"
                           "-frandom-seed=0xb0c37fd7\n-Xcudafe\n--orig_src_path_name=a%%20dir%%2c%%20100%%25/k.cu\n"
                           "-c\n%s\n-o\n%s\n", compilers->host, src, out);
    CHECK_STRING(recorded, want);
    free(want);
    free(recorded);
    free(out);
}

/* clang by path, in the mirror: the recorded arguments, the seed, the source
 * and the absolute output. It has no --time, so the table is nvcc's header line
 * alone, and its object is not rewritten. */
static void test_compile_clang(const struct test_compilers *compilers, const char *tmp, const char *dir) {
    CHECK(scan(compilers, "pkg/k.cu", "mirror_clang", 1) == 0);
    char *out = pc_format("%s/out/clang.o", dir);
    char *time = pc_format("%s/out/clang.time.csv", dir);
    test_write(time, "stale\n", 6, 0644);
    const char *args[] = {"--mirror", "mirror_clang", "--src", "pkg/k.cu", "--out", out, "--time", time};
    free(test_log(tmp));
    CHECK(test_run(pc_compile, compilers, args, sizeof args / sizeof *args) == 0);
    char *log = test_log(tmp);
    char *want = pc_format("c++ -dM -E -x c /dev/null\n"
                           "c++ -x cuda --cuda-path=%s -O3 -fPIC --offload-arch=sm_90 --no-cuda-include-ptx=sm_90 "
                           "-Wno-unused-command-line-argument -cuid=90dab9a9 -c pkg/k.cu -o %s\n",
                           compilers->toolkit, out);
    CHECK_STRING(log, want);
    free(want);
    free(log);
    char *cwd = read_scratch(tmp, "compiler.cwd");
    char *want_cwd = pc_format("%s/sandbox/mirror_clang\n", dir);
    CHECK_STRING(cwd, want_cwd);
    free(want_cwd);
    free(cwd);
    check_environment(tmp, compilers->toolkit);
    CHECK(has_text(out, "tmpxft_0001091e_00000000-6_vector_add.cudafe1.cpp"));
    char *table = test_read(time, NULL);
    CHECK_STRING(table, TIME_HEADER);
    free(table);
    free(time);
    free(out);
}

static void test_compile_cpp(const struct test_compilers *compilers, const char *tmp, const char *dir) {
    CHECK(scan(compilers, "pkg/host.cpp", "mirror_cpp", 0) == 0);
    char *out = pc_format("%s/out/host.cpp.o", dir);
    const char *args[] = {"--mirror", "mirror_cpp", "--src", "pkg/host.cpp", "--out", out};
    CHECK(test_run(pc_compile, compilers, args, sizeof args / sizeof *args) == 0);
    char *name = read_scratch(tmp, "compiler.name");
    CHECK_STRING(name, "c++\n");
    free(name);
    char *recorded = read_scratch(tmp, "compiler.args");
    char *want = pc_format("-O2\n-fPIC\n-isystem\n%s/include\n-c\npkg/host.cpp\n-o\n%s\n", compilers->toolkit, out);
    CHECK_STRING(recorded, want);
    free(want);
    free(recorded);
    check_environment(tmp, compilers->toolkit);
    /* A .cpp object is not rewritten. */
    CHECK(has_text(out, "tmpxft_0001091e_00000000-6_vector_add.cudafe1.cpp"));

    const char *timed[] = {"--mirror", "mirror_cpp", "--src", "pkg/host.cpp", "--out", out, "--time", "t.csv"};
    CHECK(test_run(pc_compile, compilers, timed, sizeof timed / sizeof *timed) == PC_USAGE);
    CHECK_STRING(pc_error, "pkg/host.cpp: --time is for .cu sources only");
    free(out);
}

static void test_compile_failures(const struct test_compilers *compilers, const char *dir) {
    /* A mirror for a source the compiler fails on, written by hand: its scan
     * would fail first. */
    test_write("mirror_fail/.please_cuda/argv", "-O3\n", 4, 0644);
    test_write("mirror_fail/pkg/fail.cu", "\n", 1, 0644);
    char *out = pc_format("%s/out/fail.cu.o", dir);
    char *time = pc_format("%s/out/fail.cu.time.csv", dir);
    test_write(out, "old\n", 4, 0644);
    const char *args[] = {"--mirror", "mirror_fail", "--src", "pkg/fail.cu", "--out", out, "--time", time};
    CHECK(test_run(pc_compile, compilers, args, sizeof args / sizeof *args) == 3);
    CHECK_STRING(pc_error, "pkg/fail.cu: the compiler exited with status 3");
    CHECK(!test_exists(out));
    CHECK(!test_exists(time));

    const char *escape[] = {"--mirror", "mirror_fail", "--src", "../fail.cu", "--out", out};
    CHECK(test_run(pc_compile, compilers, escape, sizeof escape / sizeof *escape) == PC_USAGE);
    CHECK_STRING(pc_error, "../fail.cu: the source must be a path inside the sandbox");
    /* A comma in a .cu source's name cannot be compiled; one in its
     * directory's can (test_odd_path). */
    const char *comma[] = {"--mirror", "mirror_fail", "--src", "pkg/a,b.cu", "--out", out};
    CHECK(test_run(pc_compile, compilers, comma, sizeof comma / sizeof *comma) == PC_USAGE);
    CHECK_STRING(pc_error, "pkg/a,b.cu: a .cu source whose name holds a comma cannot be compiled");
    const char *no_argv[] = {"--mirror", "nowhere", "--src", "pkg/k.cu", "--out", out};
    CHECK(test_run(pc_compile, compilers, no_argv, sizeof no_argv / sizeof *no_argv) == PC_FAILED);
    CHECK_STRING(pc_error, "cannot read nowhere/.please_cuda/argv: No such file or directory");
    const char *missing[] = {"--mirror", "mirror_fail", "--src", "pkg/fail.cu"};
    CHECK(test_run(pc_compile, compilers, missing, sizeof missing / sizeof *missing) == PC_USAGE);
    CHECK_STRING(pc_error, "compile needs --toolkit, --device-compiler, --host-compiler, --host-root, --mirror, "
                           "--src and --out");
    free(time);
    free(out);
}

/* The compiler's last command held -frandom-seed=seed. */
static void check_seed(const char *tmp, const char *seed) {
    char *recorded = read_scratch(tmp, "compiler.args");
    char *line = pc_format("\n-frandom-seed=%s\n", seed);
    CHECK(strstr(recorded, line) != NULL);
    free(line);
    free(recorded);
}

static void test_random_seed(const struct test_compilers *compilers, const char *tmp, const char *dir) {
    /* FNV-1a over the source, its NUL, then the arguments. */
    CHECK(pc_random_seed("", "", 0) == 0x050c5d1fu);
    CHECK(pc_random_seed("a", "b", 1) == 0x10f3abd2u);
    CHECK(pc_random_seed("ab", "", 0) == 0x3b481cfeu);

    /* The same source and arguments give the same seed from another mirror,
     * with the toolkit and the host compiler in other directories; another
     * source or another define gives another. */
    char *other_dir = pc_format("%s/other", dir);
    struct test_compilers other;
    test_compilers(other_dir, PC_DEVICE_NVCC_NAME, TEST_GCC_MACROS, &other);
    char *out = pc_format("%s/out/seed.o", dir);
    struct {
        const struct test_compilers *compilers;
        const char *src;
        const char *mirror;
        const char *define;
        const char *seed;
    } cases[] = {
        {compilers, "pkg/k.cu", "mirror_seed_a", NULL, "0x27af0bcb"},
        {&other, "pkg/k.cu", "mirror_seed_b", NULL, "0x27af0bcb"},
        {compilers, "pkg/k2.cu", "mirror_seed_c", NULL, "0xda45fe2b"},
        {compilers, "pkg/k.cu", "mirror_seed_d", "X=1", "0x226d0b86"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        const char *scan_args[] = {"--src", cases[i].src, "--out", cases[i].mirror, "--default-cuda-flags", "-O3",
                                   "--default-cxx-flags", "-O2", "--arch", "sm_90", "--define", cases[i].define};
        size_t scan_len = sizeof scan_args / sizeof *scan_args;
        CHECK(test_run(pc_scan, cases[i].compilers, scan_args, cases[i].define ? scan_len : scan_len - 2) == 0);
        const char *args[] = {"--mirror", cases[i].mirror, "--src", cases[i].src, "--out", out};
        CHECK(test_run(pc_compile, cases[i].compilers, args, sizeof args / sizeof *args) == 0);
        check_seed(tmp, cases[i].seed);
    }
    free(out);
    test_compilers_free(&other);
    free(other_dir);
}

/* rdc and dlto are among the arguments the scan records, so they reach the
 * seed: the same source compiled each way has names of its own. */
static void test_relocatable_seed(const struct test_compilers *compilers, const char *tmp, const char *dir) {
    char *out = pc_format("%s/out/relocatable.o", dir);
    struct {
        const char *mirror;
        const char *argv;
        const char *dlto;
        const char *seed;
    } cases[] = {
        {"mirror_rdc", "--compiler-bindir\n@HOST@\n-O3\n-Xcompiler\n-fPIC\n-gencode\narch=compute_90,code=sm_90\n-rdc=true\n",
         NULL, "0x14cc6bb6"},
        {"mirror_dlto", "--compiler-bindir\n@HOST@\n-O3\n-Xcompiler\n-fPIC\n-gencode\narch=compute_90,code=lto_90\n-rdc=true\n",
         "--dlto", "0x2899a91d"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        const char *scan_args[] = {"--src", "pkg/k.cu", "--out", cases[i].mirror, "--default-cuda-flags", "-O3",
                                   "--default-cxx-flags", "-O2", "--arch", "sm_90", "--rdc", cases[i].dlto};
        size_t scan_len = sizeof scan_args / sizeof *scan_args;
        CHECK(test_run(pc_scan, compilers, scan_args, cases[i].dlto ? scan_len : scan_len - 1) == 0);
        char *path = pc_format("%s/.please_cuda/argv", cases[i].mirror);
        char *argv = test_read(path, NULL);
        CHECK_STRING(argv, cases[i].argv);
        free(argv);
        free(path);
        const char *args[] = {"--mirror", cases[i].mirror, "--src", "pkg/k.cu", "--out", out};
        CHECK(test_run(pc_compile, compilers, args, sizeof args / sizeof *args) == 0);
        check_seed(tmp, cases[i].seed);
    }
    free(out);
}

static void test_scan_without_arch(const struct test_compilers *compilers) {
    CHECK(scan(compilers, "pkg/k.cu", "mirror_none", 0) == PC_USAGE);
    CHECK_STRING(pc_error, "pkg/k.cu: no GPU generations (set Archs or archs)");
    CHECK(!test_exists("mirror_none"));
}

int main(void) {
    test_start("compile_test");
    test_command_order();
    test_relocatable();
    test_torch();
    test_archs();
    test_environment();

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
    for (size_t i = 0; i < sizeof FORBIDDEN / sizeof *FORBIDDEN; i++) {
        CHECK(setenv(FORBIDDEN[i], "/nonexistent", 1) == 0);
    }
    char *sandbox = pc_format("%s/sandbox", dir);
    const char *files[] = {"pkg/k.cu", "pkg/k2.cu", "pkg/host.cpp", "pkg/a.h", "pkg/b h.h", "pkg/d$x.h",
                           "pkg/device_only.h", "a dir, 100%/k.cu"};
    for (size_t i = 0; i < sizeof files / sizeof *files; i++) {
        char *path = pc_format("%s/%s", sandbox, files[i]);
        test_write(path, "\n", 1, 0644);
        free(path);
    }
    CHECK(chdir(sandbox) == 0);

    test_toolchain(dir, tmp);
    test_scan_without_arch(&nvcc);
    test_compile_cpp(&nvcc, tmp, dir);
    test_compile_cpp(&clang, tmp, dir);
    test_compile_failures(&nvcc, dir);
    test_compile_cu(&nvcc, tmp, dir);
    test_odd_path(&nvcc, tmp, dir);
    test_compile_clang(&clang, tmp, dir);
    test_random_seed(&nvcc, tmp, dir);
    test_relocatable_seed(&nvcc, tmp, dir);

    free(sandbox);
    free(tmp);
    test_compilers_free(&clang);
    test_compilers_free(&nvcc);
    free(clang_dir);
    free(dir);
    test_passed();
    return 0;
}
