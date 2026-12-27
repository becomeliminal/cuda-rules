/*
 * please_cuda link: the names a CPython's version gives, the link commands of
 * a module and of a program with each device compiler, and the check for
 * PyInit_<module>, with the fake compilers.
 *
 * The object the fake compiler "links" is testdata/extension.so, a shared
 * object that defines PyInit_fixture and calls PyInit_undefined, which it
 * does not define:
 *   gcc -shared -fPIC -Os -fno-asynchronous-unwind-tables -nostdlib -s \
 *     -Wl,--build-id=none,-z,noseparate-code,-z,norelro,-z,max-page-size=16
 */
#include "test_support.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FIXTURE_FILE "fixture.cpython-313-x86_64-linux-gnu.so"

static void test_names(void) {
    char *version = NULL;
    CHECK(pc_python_version("python/include", &version) == 0);
    CHECK_STRING(version, "313");
    char *file = pc_python_extension_file("fixture", version);
    CHECK_STRING(file, FIXTURE_FILE);
    char *tag = pc_python_wheel_tag(version);
    CHECK_STRING(tag, "cp313-cp313-linux_x86_64");
    free(tag);
    free(version);
    tag = pc_python_wheel_tag(NULL);
    CHECK_STRING(tag, "py3-none-any");
    free(tag);

    char *module = NULL;
    version = NULL;
    CHECK(pc_python_parse_extension_file(file, &module, &version) == 0);
    CHECK_STRING(module, "fixture");
    CHECK_STRING(version, "313");
    free(version);
    free(module);
    free(file);

    /* A module of a package is in the package's directory. */
    file = pc_python_extension_file("one.two_2._three", "314");
    CHECK_STRING(file, "one/two_2/_three.cpython-314-x86_64-linux-gnu.so");
    CHECK(pc_python_parse_extension_file(file, &module, &version) == 0);
    CHECK_STRING(module, "one.two_2._three");
    CHECK_STRING(version, "314");
    free(version);
    free(module);
    free(file);
    const char *bad[] = {
        "fixture.so",
        "one/.cpython-313-x86_64-linux-gnu.so",
        "one.cpython-313-x86_64-linux-gnu.so/two.so",
        ".cpython-313-x86_64-linux-gnu.so",
        "fixture.cpython--x86_64-linux-gnu.so",
        "fixture.cpython-313-darwin.so",
        "fixture.cpython-313-x86_64-linux-gnu.so.1",
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        CHECK(pc_python_parse_extension_file(bad[i], &module, &version) == PC_FAILED);
        char *want = pc_format("%s is not named as an extension module: "
                               "<module>.cpython-<version>-x86_64-linux-gnu.so", bad[i]);
        CHECK_STRING(pc_error, want);
        free(want);
    }

    CHECK(pc_python_version("python/none", &version) == PC_FAILED);
    CHECK_STRING(pc_error, "cannot read python/none/patchlevel.h: No such file or directory");
    const char no_minor[] = "#define PY_MAJOR_VERSION 3\n#define PY_MINOR_VERSION_X 1\n#undef PY_MINOR_VERSION\n";
    test_write("python/no_minor/patchlevel.h", no_minor, sizeof no_minor - 1, 0644);
    CHECK(pc_python_version("python/no_minor", &version) == PC_FAILED);
    CHECK_STRING(pc_error, "python/no_minor/patchlevel.h defines no PY_MINOR_VERSION");
}

/* Runs link with the flags of base, then extra. */
static int run_flags(const struct test_compilers *compilers, const char *const *base, size_t base_len,
                     const char *const *extra, size_t extra_len) {
    struct pc_list args = {0};
    for (size_t i = 0; i < base_len; i++) {
        pc_list_add(&args, base[i]);
    }
    for (size_t i = 0; i < extra_len; i++) {
        pc_list_add(&args, extra[i]);
    }
    int status = test_run(pc_link, compilers, (const char *const *)args.items, args.len);
    pc_list_free(&args);
    return status;
}

/* Links a module over torch, with the flags every such link needs, then
 * extra. */
static int run_link(const struct test_compilers *compilers, const char *module, const char *const *extra,
                    size_t extra_len) {
    const char *base[] = {"--module", module, "--out-dir", "out", "--torch"};
    return run_flags(compilers, base, sizeof base / sizeof *base, extra, extra_len);
}

/* Links a module that is not over torch into plain, as run_link does. */
static int run_plain(const struct test_compilers *compilers, const char *module, const char *const *extra,
                     size_t extra_len) {
    const char *base[] = {"--module", module, "--out-dir", "plain"};
    return run_flags(compilers, base, sizeof base / sizeof *base, extra, extra_len);
}

/* Links the program bin/program, with extra after the flag it needs. */
static int run_executable(const struct test_compilers *compilers, const char *const *extra, size_t extra_len) {
    const char *base[] = {"--executable", "bin/program"};
    return run_flags(compilers, base, sizeof base / sizeof *base, extra, extra_len);
}

static void test_command(const struct test_compilers *compilers, const char *tmp) {
    /* Every .o below the working directory, sorted bytewise: a symlink to a
     * file is one, a directory and what a symlinked one holds are not. */
    const char *files[] = {
        "pkg/b.o", "pkg/a.o", "pkg/a.o.d", "Z.o", "pkg/sub/c.cu.o", "pkg/dir.o/d.o", "pkg/notes.txt", "real/x",
    };
    for (size_t i = 0; i < sizeof files / sizeof *files; i++) {
        test_write(files[i], "object\n", 7, 0644);
    }
    CHECK(symlink("../real/x", "pkg/l.o") == 0);
    CHECK(symlink("sub", "pkg/again") == 0);

    const char *flags[] = {
        "--ld", "-Lpkg/torch/lib", "--ld", "-lc10", "--python-include", "python/include", "--ld", "-z now",
        "--runpath", "$ORIGIN/../lib", "--runpath", "/opt/lib", "--device-libs", "pkg/libs",
    };
    test_write("pkg/libs/000-device", "library\n", 8, 0644);
    CHECK(run_link(compilers, "fixture", flags, sizeof flags / sizeof *flags) == 0);

    char *path = pc_format("%s/compiler.name", tmp);
    char *name = test_read(path, NULL);
    CHECK_STRING(name, "c++\n");
    free(name);
    free(path);
    path = pc_format("%s/compiler.args", tmp);
    char *args = test_read(path, NULL);
    char *want = pc_format("-shared\n-o\nout/" FIXTURE_FILE "\n"
                           "Z.o\npkg/a.o\npkg/b.o\npkg/dir.o/d.o\npkg/l.o\npkg/sub/c.cu.o\npkg/libs/000-device\n"
                           "-Wl,--build-id=none\n-Wl,-Lpkg/torch/lib\n-Wl,-lc10\n-Wl,-z,now\n"
                           "-L%s/lib\n-lcudart\n-Wl,-rpath,$ORIGIN/../lib\n-Wl,-rpath,/opt/lib\n", compilers->toolkit);
    CHECK_STRING(args, want);
    free(want);
    free(args);
    free(path);

    struct pc_list outputs = {0};
    test_tree("out", &outputs);
    char *listed = test_join(&outputs);
    CHECK_STRING(listed, FIXTURE_FILE "\n");
    free(listed);
    pc_list_free(&outputs);
}

/* The one run of the linker since the last call was want, by path. */
static void check_link(const char *tmp, const char *path, const char *want) {
    char *path_file = pc_format("%s/compiler.path", tmp);
    char *run_path = test_read(path_file, NULL);
    char *want_path = pc_format("%s\n", path);
    CHECK_STRING(run_path, want_path);
    free(want_path);
    free(run_path);
    free(path_file);
    char *log = test_log(tmp);
    char *runs = pc_format("c++ -dM -E -x c /dev/null\n%s", want);
    CHECK_STRING(log, runs);
    free(runs);
    free(log);
}

/* clang device-links the relocatable objects in this link, so with it --rdc
 * and --dlto add its flags, for each --arch. With nvcc the device link is an
 * object of its own, and they add nothing; nor do they with neither. */
static void test_device_link(const struct test_compilers *nvcc, const struct test_compilers *clang, const char *tmp) {
    const char *flags[] = {"--python-include", "python/include", "--arch", "sm_90", "--arch", "sm_100a",
                           "--rdc", "--dlto"};
    char *rest = pc_format("Z.o pkg/a.o pkg/b.o pkg/dir.o/d.o pkg/l.o pkg/sub/c.cu.o -Wl,--build-id=none "
                           "-L%s/lib -lcudart", clang->toolkit);
    char *plain = pc_format("c++ -shared -o out/" FIXTURE_FILE " %s\n", rest);
    /* clang runs by a path relative to this directory, and keeps it, so no
     * absolute path reaches the device image. */
    char *device = pc_format("--cuda-path=%s --offload-arch=sm_90 --offload-arch=sm_100a "
                             "-no-canonical-prefixes -Xoffload-compiler -no-canonical-prefixes %s", clang->toolkit, rest);
    struct {
        size_t len;
        const char *mode;
    } cases[] = {
        {7, "--offload-new-driver -fgpu-rdc"},
        {8, "--offload-new-driver -fgpu-rdc -foffload-lto"},
    };
    free(test_log(tmp));
    CHECK(run_link(clang, "fixture", flags, 6) == 0);
    check_link(tmp, clang->host, plain);
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        CHECK(run_link(clang, "fixture", flags, cases[i].len) == 0);
        char *want = pc_format("c++ -shared -o out/" FIXTURE_FILE " %s %s\n", cases[i].mode, device);
        check_link(tmp, "../clang/host/bin/c++", want);
        free(want);
    }

    struct test_compilers mixed = *clang;
    mixed.device = nvcc->device;
    CHECK(run_link(&mixed, "fixture", flags, 8) == 0);
    check_link(tmp, clang->host, plain);
    free(device);
    free(plain);
    free(rest);
}

/* What links bin/program, from the objects to the end of the command, with the
 * libraries libs after the objects and the arguments ld before the toolkit.
 * The objects are test_command's. */
static char *executable_rest(const struct test_compilers *compilers, const char *libs, const char *ld) {
    return pc_format("Z.o pkg/a.o pkg/b.o pkg/dir.o/d.o pkg/l.o pkg/sub/c.cu.o %s-Wl,--build-id=none %s-L%s/lib "
                     "-Wl,-Bstatic -lcudart_static -Wl,-Bdynamic -ldl -lrt -lpthread", libs, ld, compilers->toolkit);
}

static void test_executable(const struct test_compilers *nvcc, const struct test_compilers *clang, const char *tmp) {
    const char *ld_flags[] = {"--ld", "-Lpkg/lib", "--ld", "-lcublas", "--ld", "-z now"};
    const char *lib_flags[] = {"--device-libs", "second", "--device-libs", "first"};
    const char *libs[] = {"second/000-z", "second/001-a", "first/000-m"};
    for (size_t i = 0; i < sizeof libs / sizeof *libs; i++) {
        test_write(libs[i], "library\n", 8, 0644);
    }
    struct {
        const char *const *flags;
        size_t len;
        const char *libs;
        const char *ld;
    } cases[] = {
        {NULL, 0, "", ""},
        {ld_flags, sizeof ld_flags / sizeof *ld_flags, "", "-Wl,-Lpkg/lib -Wl,-lcublas -Wl,-z,now "},
        {lib_flags, sizeof lib_flags / sizeof *lib_flags, "second/000-z second/001-a first/000-m ", ""},
    };
    free(test_log(tmp));
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        CHECK(run_executable(nvcc, cases[i].flags, cases[i].len) == 0);
        char *rest = executable_rest(nvcc, cases[i].libs, cases[i].ld);
        char *want = pc_format("c++ -o bin/program %s\n", rest);
        check_link(tmp, nvcc->host, want);
        free(want);
        free(rest);
        CHECK(test_exists("bin/program"));
    }

    /* As in a module's link, clang links the relocatable device code here,
     * and nvcc has a device link of its own. */
    const char *rdc[] = {"--arch", "sm_90", "--rdc", "--dlto", "--device-libs", "first"};
    char *rest = executable_rest(clang, "first/000-m ", "");
    char *want = pc_format("c++ -o bin/program --offload-new-driver -fgpu-rdc -foffload-lto --cuda-path=%s "
                           "--offload-arch=sm_90 -no-canonical-prefixes -Xoffload-compiler -no-canonical-prefixes "
                           "%s\n", clang->toolkit, rest);
    CHECK(run_executable(clang, rdc, sizeof rdc / sizeof *rdc) == 0);
    check_link(tmp, "../clang/host/bin/c++", want);
    free(want);
    free(rest);
    rest = executable_rest(clang, "", "");
    want = pc_format("c++ -o bin/program %s\n", rest);
    CHECK(run_executable(clang, NULL, 0) == 0);
    check_link(tmp, clang->host, want);
    free(want);
    free(rest);
    rest = executable_rest(nvcc, "first/000-m ", "");
    want = pc_format("c++ -o bin/program %s\n", rest);
    CHECK(run_executable(nvcc, rdc, sizeof rdc / sizeof *rdc) == 0);
    check_link(tmp, nvcc->host, want);
    free(want);
    free(rest);

    /* A flag of a module's link is refused, whatever its value. */
    const char *module_flags[][2] = {
        {"--module", "fixture"},
        {"--python-include", "python/include"},
        {"--out-dir", "out"},
        {"--runpath", "$ORIGIN/../lib"},
        {"--torch", "--rdc"},
    };
    for (size_t i = 0; i < sizeof module_flags / sizeof *module_flags; i++) {
        CHECK(run_executable(nvcc, module_flags[i], 2) == PC_USAGE);
        CHECK_STRING(pc_error, "link: --executable takes no --module, --python-include, --out-dir, --runpath or "
                               "--torch");
    }
    char *no_compilers[] = {"--executable", "bin/program", NULL};
    CHECK(pc_link(2, no_compilers) == PC_USAGE);
    CHECK_STRING(pc_error, "link: --executable needs --toolkit, --device-compiler, --host-compiler and --host-root");
    const char *no_libs[] = {"--device-libs", "none"};
    CHECK(run_executable(nvcc, no_libs, 2) == PC_FAILED);
    CHECK_STRING(pc_error, "cannot list none: No such file or directory");
}

/* A module of a package goes into the package's directory, and its function is
 * named after the last part of its name. */
static void test_nested(const struct test_compilers *compilers, const char *tmp) {
    const char *python[] = {"--python-include", "python/include"};
    free(test_log(tmp));
    CHECK(run_link(compilers, "one.two.fixture", python, 2) == 0);
    char *want = pc_format("c++ -shared -o out/one/two/" FIXTURE_FILE " Z.o pkg/a.o pkg/b.o pkg/dir.o/d.o pkg/l.o "
                           "pkg/sub/c.cu.o -Wl,--build-id=none -L%s/lib -lcudart\n", compilers->toolkit);
    check_link(tmp, compilers->host, want);
    free(want);
    CHECK(test_exists("out/one/two/" FIXTURE_FILE));

    CHECK(run_link(compilers, "fixture.other", python, 2) == PC_FAILED);
    CHECK_STRING(pc_error, "fixture.other: no PyInit_other; does the binding use TORCH_EXTENSION_NAME?");
    CHECK(!test_exists("out/fixture/other.cpython-313-x86_64-linux-gnu.so"));

    const char *bad[] = {"", ".fixture", "fixture.", "one..fixture", "one/fixture", "one.../fixture", "one.a-b"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        CHECK(run_link(compilers, bad[i], python, 2) == PC_USAGE);
        char *message = pc_format("link: the module \"%s\" is not a C identifier, or several joined by dots", bad[i]);
        CHECK_STRING(pc_error, message);
        free(message);
    }
}

/* A module that is not over torch needs the CUDA runtime only when it calls
 * it. */
static void test_plain(const struct test_compilers *compilers, const char *tmp) {
    const char *python[] = {"--python-include", "python/include", "--runpath", "$ORIGIN/lib"};
    free(test_log(tmp));
    CHECK(run_plain(compilers, "one.fixture", python, 4) == 0);
    char *want = pc_format("c++ -shared -o plain/one/" FIXTURE_FILE " Z.o pkg/a.o pkg/b.o pkg/dir.o/d.o pkg/l.o "
                           "pkg/sub/c.cu.o -Wl,--build-id=none -L%s/lib -Wl,--as-needed -lcudart "
                           "-Wl,--no-as-needed -Wl,-rpath,$ORIGIN/lib\n", compilers->toolkit);
    check_link(tmp, compilers->host, want);
    free(want);

    CHECK(run_plain(compilers, "one.other", python, 2) == PC_FAILED);
    CHECK_STRING(pc_error, "one.other: no PyInit_other; does the binding name its module other?");
    CHECK(run_plain(compilers, "one.fixture", NULL, 0) == PC_FAILED);
    CHECK_STRING(pc_error, "one.fixture: no --python-include; is a python_headers target among the deps?");
}

/* Remote execution puts the toolkit and the host compiler below the working
 * directory; the objects they hold (fixture.o, crt1.o) are not ones to
 * link. */
static void test_tools_inside(const struct test_compilers *clang, const char *tmp, const char *sandbox) {
    CHECK(chdir(sandbox) == 0);
    test_write("pkg/a.o", "object\n", 7, 0644);
    test_write("tools/host/sysroot/usr/lib/crt1.o", "object\n", 7, 0644);
    const char *flags[] = {"--python-include", "python/include", "--arch", "sm_90", "--rdc"};
    free(test_log(tmp));
    CHECK(run_link(clang, "fixture", flags, 5) == 0);
    char *want = pc_format("c++ -shared -o out/" FIXTURE_FILE " --offload-new-driver -fgpu-rdc --cuda-path=%s "
                           "--offload-arch=sm_90 -no-canonical-prefixes -Xoffload-compiler -no-canonical-prefixes "
                           "pkg/a.o -Wl,--build-id=none -L%s/lib -lcudart\n", clang->toolkit, clang->toolkit);
    check_link(tmp, "tools/host/bin/c++", want);
    free(want);
}

/* Links with extra, the working directory being test_tools_inside's, and
 * compares what follows the object with rest. */
static void check_archives(const struct test_compilers *compilers, const char *tmp, const char *const *extra,
                           size_t extra_len, const char *rest) {
    CHECK(run_executable(compilers, extra, extra_len) == 0);
    char *want = pc_format("c++ -o bin/program pkg/a.o %s-L%s/lib -Wl,-Bstatic -lcudart_static -Wl,-Bdynamic -ldl -lrt "
                           "-lpthread\n", rest, compilers->toolkit);
    check_link(tmp, compilers->host, want);
    free(want);
}

/* The archives of C++ libraries follow the objects, sorted, in one group with
 * the device libraries, and come before the linker flags. */
static void test_archives(const struct test_compilers *inside, const char *tmp) {
    /* Archives that are not C++ libraries: the toolkit's, the compiler's, the
     * libraries of a device link and the runtime a C++ program lists. With
     * them alone the command is the one with no archive. */
    const char *others[] = {
        "tools/toolkit/lib/libcufilt.a", "tools/host/sysroot/usr/lib/libc.a", "pkg/libs/000-device.a",
        "toolkit/libcudart_static.a",
    };
    for (size_t i = 0; i < sizeof others / sizeof *others; i++) {
        test_write(others[i], "library\n", 8, 0644);
    }
    const char *flags[] = {"--device-libs", "pkg/libs", "--ld", "-lz", "--alwayslink", "pkg/libplugin.a",
                           "--alwayslink", "/libroot.a"};
    free(test_log(tmp));
    check_archives(inside, tmp, flags, 4, "pkg/libs/000-device.a -Wl,--build-id=none -Wl,-lz ");

    const char *libraries[] = {"pkg/libs2.a", "pkg/libplugin.a", "libroot.a", "other/libbase.a"};
    for (size_t i = 0; i < sizeof libraries / sizeof *libraries; i++) {
        test_write(libraries[i], "library\n", 8, 0644);
    }
    check_archives(inside, tmp, flags, 4,
                   "-Wl,--start-group pkg/libs/000-device.a libroot.a other/libbase.a pkg/libplugin.a pkg/libs2.a "
                   "-Wl,--end-group -Wl,--build-id=none -Wl,-lz ");
    check_archives(inside, tmp, flags, 8,
                   "-Wl,--start-group pkg/libs/000-device.a "
                   "-Wl,--whole-archive libroot.a -Wl,--no-whole-archive other/libbase.a "
                   "-Wl,--whole-archive pkg/libplugin.a -Wl,--no-whole-archive pkg/libs2.a -Wl,--end-group "
                   "-Wl,--build-id=none -Wl,-lz ");

    /* A module's link takes them too. */
    const char *module[] = {"--python-include", "python/include", "--device-libs", "pkg/libs"};
    CHECK(run_link(inside, "fixture", module, sizeof module / sizeof *module) == 0);
    char *want = pc_format("c++ -shared -o out/" FIXTURE_FILE " pkg/a.o -Wl,--start-group pkg/libs/000-device.a "
                           "libroot.a other/libbase.a pkg/libplugin.a pkg/libs2.a -Wl,--end-group -Wl,--build-id=none "
                           "-L%s/lib -lcudart\n", inside->toolkit);
    check_link(tmp, inside->host, want);
    free(want);

    /* One that is not over torch links the static runtime when it is given. */
    CHECK(run_plain(inside, "fixture", module, sizeof module / sizeof *module) == 0);
    want = pc_format("c++ -shared -o plain/" FIXTURE_FILE " pkg/a.o -Wl,--start-group pkg/libs/000-device.a "
                     "libroot.a other/libbase.a pkg/libplugin.a pkg/libs2.a toolkit/libcudart_static.a "
                     "-Wl,--end-group -Wl,--build-id=none -L%s/lib -Wl,--as-needed -lcudart -Wl,--no-as-needed\n",
                     inside->toolkit);
    check_link(tmp, inside->host, want);
    free(want);

    const char *missing[] = {"--alwayslink", "pkg/libmissing.a"};
    CHECK(run_executable(inside, missing, 2) == PC_FAILED);
    CHECK_STRING(pc_error, "bin/program: pkg/libmissing.a sets alwayslink, but is not among the files to link");
}

static void check_fails(const struct test_compilers *compilers, const char *module, const char *const *extra,
                        size_t extra_len, int status, const char *message) {
    CHECK(run_link(compilers, module, extra, extra_len) == status);
    CHECK_STRING(pc_error, message);
}

static void test_failures(const struct test_compilers *compilers) {
    const char *python[] = {"--python-include", "python/include"};

    /* A module that does not define its function, or only refers to it, is
     * not left behind. */
    check_fails(compilers, "other", python, 2, PC_FAILED,
                "other: no PyInit_other; does the binding use TORCH_EXTENSION_NAME?");
    CHECK(!test_exists("out/other.cpython-313-x86_64-linux-gnu.so"));
    check_fails(compilers, "undefined", python, 2, PC_FAILED,
                "undefined: no PyInit_undefined; does the binding use TORCH_EXTENSION_NAME?");
    CHECK(!test_exists("out/undefined.cpython-313-x86_64-linux-gnu.so"));

    check_fails(compilers, "fixture", NULL, 0, PC_FAILED,
                "fixture: no --python-include; is a torch_headers target among the deps?");
    const char *missing[] = {"--python-include", "python/none"};
    check_fails(compilers, "fixture", missing, 2, PC_FAILED,
                "cannot read python/none/patchlevel.h: No such file or directory");
    const char *two[] = {"--python-include", "python/include", "--python-include", "python/none"};
    check_fails(compilers, "fixture", two, 4, PC_USAGE,
                "link: two CPythons to link for, python/include and python/none");
    check_fails(compilers, "../fixture", python, 2, PC_USAGE, "link: the module \"../fixture\" is not a C identifier, or several joined by dots");
    const char *unknown[] = {"--bogus", "x"};
    check_fails(compilers, "fixture", unknown, 2, PC_USAGE, "link: unknown flag --bogus");
    const char *no_value[] = {"--ld"};
    check_fails(compilers, "fixture", no_value, 1, PC_USAGE, "link: --ld needs a value");

    char *no_compilers[] = {"--module", "fixture", "--out-dir", "out", NULL};
    CHECK(pc_link(4, no_compilers) == PC_USAGE);
    CHECK_STRING(pc_error, "link needs --toolkit, --device-compiler, --host-compiler, --host-root, --module and "
                           "--out-dir");

    /* The linker's own status. */
    char *linked = pc_format("%s/fixture.o", compilers->host_root);
    CHECK(unlink(linked) == 0);
    free(linked);
    check_fails(compilers, "fixture", python, 2, PC_FAILED, "fixture: the linker exited with status 1");
    CHECK(run_executable(compilers, NULL, 0) == PC_FAILED);
    CHECK_STRING(pc_error, "bin/program: the linker exited with status 1");
    CHECK(!test_exists("bin/program"));

    CHECK(pc_mkdirs("empty/python/include") == 0);
    size_t len = 0;
    char *header = test_read("python/include/patchlevel.h", &len);
    test_write("empty/python/include/patchlevel.h", header, len, 0644);
    free(header);
    CHECK(chdir("empty") == 0);
    check_fails(compilers, "fixture", python, 2, PC_FAILED, "fixture: no .o file to link");
    CHECK(run_executable(compilers, NULL, 0) == PC_FAILED);
    CHECK_STRING(pc_error, "bin/program: no .o file to link");
}

int main(void) {
    test_start("link_test");
    char *dir = test_scratch();
    char *clang_dir = pc_format("%s/clang", dir);
    char *remote = pc_format("%s/remote", dir);
    char *remote_tools = pc_format("%s/tools", remote);
    struct test_compilers nvcc;
    struct test_compilers clang;
    struct test_compilers inside;
    test_compilers(dir, PC_DEVICE_NVCC_NAME, TEST_GCC_MACROS, &nvcc);
    test_compilers(clang_dir, PC_DEVICE_CLANG_NAME, TEST_CLANG_MACROS, &clang);
    test_compilers(remote_tools, PC_DEVICE_CLANG_NAME, TEST_CLANG_MACROS, &inside);
    char *tmp = pc_format("%s/tmp", dir);
    char *sandbox = pc_format("%s/sandbox", dir);
    size_t len = 0;
    char *header_path = test_data("PATCHLEVEL");
    char *header = test_read(header_path, &len);
    free(header_path);
    CHECK(pc_mkdirs(tmp) == 0);
    CHECK(pc_mkdirs(sandbox) == 0);
    CHECK(setenv("TMPDIR", tmp, 1) == 0);
    const char *sandboxes[] = {remote, sandbox};
    for (size_t i = 0; i < sizeof sandboxes / sizeof *sandboxes; i++) {
        CHECK(chdir(sandboxes[i]) == 0);
        test_write("python/include/patchlevel.h", header, len, 0644);
    }

    test_names();
    test_command(&nvcc, tmp);
    test_device_link(&nvcc, &clang, tmp);
    test_executable(&nvcc, &clang, tmp);
    test_nested(&nvcc, tmp);
    test_plain(&nvcc, tmp);
    test_failures(&nvcc);
    test_tools_inside(&inside, tmp, remote);
    test_archives(&inside, tmp);

    free(header);
    free(sandbox);
    free(tmp);
    test_compilers_free(&inside);
    test_compilers_free(&clang);
    test_compilers_free(&nvcc);
    free(remote_tools);
    free(remote);
    free(clang_dir);
    free(dir);
    test_passed();
    return 0;
}
