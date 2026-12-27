/*
 * please_cuda package: the installed tree of two sources and an extension,
 * byte for byte against testdata/package, and the inputs it refuses.
 */
#include "test_support.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define INFO "vector_add-0.1.0.dist-info"
#define EXTENSION_FILE "vector_add_ext.cpython-313-x86_64-linux-gnu.so"

/* Runs package for vector-add 0.1.0 into tree and dist, with extra flags, and
 * keeps what it prints in the file stdout.txt. */
static int run_package(const char *tree, const char *const *extra, size_t extra_len) {
    const char *base[] = {
        "--distribution", "vector-add", "--version", "0.1.0", "--out-tree", tree, "--out-wheel-dir", "dist",
    };
    size_t base_len = sizeof base / sizeof *base;
    char **argv = pc_alloc((base_len + extra_len + 1) * sizeof *argv);
    for (size_t i = 0; i < base_len; i++) {
        argv[i] = (char *)base[i];
    }
    for (size_t i = 0; i < extra_len; i++) {
        argv[base_len + i] = (char *)extra[i];
    }
    argv[base_len + extra_len] = NULL;

    int terminal = dup(STDOUT_FILENO);
    int file = open("stdout.txt", O_WRONLY | O_CREAT | O_TRUNC, 0644);
    CHECK(terminal >= 0 && file >= 0 && dup2(file, STDOUT_FILENO) >= 0 && close(file) == 0);
    int status = pc_package((int)(base_len + extra_len), argv);
    CHECK(fflush(stdout) == 0 && dup2(terminal, STDOUT_FILENO) >= 0 && close(terminal) == 0);
    free(argv);
    return status;
}

static void check_printed(const char *want) {
    char *got = test_read("stdout.txt", NULL);
    CHECK_STRING(got, want);
    free(got);
}

static void check_file(const char *path, const char *want, mode_t mode) {
    char *got = test_read(path, NULL);
    CHECK_STRING(got, want);
    free(got);
    struct stat info;
    CHECK(stat(path, &info) == 0);
    CHECK((info.st_mode & 07777) == mode);
}

/* The dist-info directory's files, as testdata/package has them. */
struct goldens {
    char *metadata;
    char *wheel;
    char *top_level;
    char *record;
};

static void test_installed_tree(const struct goldens *goldens) {
    const char *flags[] = {
        "--py", "pkg/vector_add/__init__.py=vector_add/__init__.py",
        "--py", "pkg/vector_add/ops/add.py=vector_add/ops/add.py",
        "--extension", "pkg/vector_add_ext.ext",
        "--requires", "torch",
        "--requires", "einops>=0.8",
    };
    CHECK(run_package("tree", flags, sizeof flags / sizeof *flags) == 0);

    struct pc_list files = {0};
    test_tree("tree", &files);
    char *listed = test_join(&files);
    CHECK_STRING(listed, INFO "/METADATA\n" INFO "/RECORD\n" INFO "/WHEEL\n" INFO "/top_level.txt\n"
                         "vector_add/__init__.py\nvector_add/ops/add.py\n" EXTENSION_FILE "\n");
    free(listed);
    pc_list_free(&files);

    check_file("tree/vector_add/__init__.py", "from vector_add_ext import vector_add\n", 0644);
    check_file("tree/vector_add/ops/add.py", "\"\"\"Adds.\"\"\"\n", 0644);
    struct stat info;
    CHECK(stat("tree/" EXTENSION_FILE, &info) == 0 && (info.st_mode & 07777) == 0755);
    check_file("tree/" INFO "/METADATA", goldens->metadata, 0644);
    check_file("tree/" INFO "/WHEEL", goldens->wheel, 0644);
    check_file("tree/" INFO "/top_level.txt", goldens->top_level, 0644);
    check_file("tree/" INFO "/RECORD", goldens->record, 0644);

    check_printed("dist/vector_add-0.1.0-cp313-cp313-linux_x86_64.whl\n");
    struct pc_list wheels = {0};
    test_tree("dist", &wheels);
    CHECK(wheels.len == 0);
}

/* An extension goes to its path in its own directory, among the sources of the
 * packages that hold it, and its wheel is still for one CPython. */
static void test_nested(void) {
    const char *flags[] = {
        "--py", "pkg/vector_add/__init__.py=acme/__init__.py",
        "--extension", "pkg/nested.ext",
        "--extension", "pkg/vector_add_ext.ext",
    };
    CHECK(run_package("nested", flags, sizeof flags / sizeof *flags) == 0);
    struct pc_list files = {0};
    test_tree("nested", &files);
    char *listed = test_join(&files);
    CHECK_STRING(listed, "acme/__init__.py\nacme/ops/_C.cpython-313-x86_64-linux-gnu.so\n"
                         INFO "/METADATA\n" INFO "/RECORD\n" INFO "/WHEEL\n" INFO "/top_level.txt\n"
                         EXTENSION_FILE "\n");
    free(listed);
    pc_list_free(&files);
    struct stat info;
    CHECK(stat("nested/acme/ops/_C.cpython-313-x86_64-linux-gnu.so", &info) == 0 && (info.st_mode & 07777) == 0755);
    check_file("nested/" INFO "/WHEEL",
               "Wheel-Version: 1.0\nGenerator: please_cuda\nRoot-Is-Purelib: false\nTag: cp313-cp313-linux_x86_64\n",
               0644);
    check_file("nested/" INFO "/top_level.txt", "acme\nvector_add_ext\n", 0644);
    check_printed("dist/vector_add-0.1.0-cp313-cp313-linux_x86_64.whl\n");
}

/* A package with no extension: any interpreter, and a module of its own. */
static void test_pure(void) {
    const char *flags[] = {
        "--py", "pkg/helper.py=helper.py",
        "--py", "pkg/py.typed=vector_add/py.typed",
        "--py", "pkg/vector_add/__init__.py=./vector_add//__init__.py",
    };
    CHECK(run_package("pure", flags, sizeof flags / sizeof *flags) == 0);
    check_file("pure/" INFO "/METADATA", "Metadata-Version: 2.1\nName: vector-add\nVersion: 0.1.0\n", 0644);
    check_file("pure/" INFO "/WHEEL",
               "Wheel-Version: 1.0\nGenerator: please_cuda\nRoot-Is-Purelib: true\nTag: py3-none-any\n", 0644);
    check_file("pure/" INFO "/top_level.txt", "helper\nvector_add\n", 0644);
    check_printed("dist/vector_add-0.1.0-py3-none-any.whl\n");
}

/* The file names hold the distribution's name normalised, so that an installer
 * can parse them, and METADATA holds it as it was given. */
static void test_file_names(void) {
    const char *cases[][2] = {
        {"acme--payments", "acme_payments"},
        {"Acme.Pay_-.ments2", "acme_pay_ments2"},
        {"x", "x"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        char *tree = pc_format("named%zu", i);
        const char *flags[] = {"--distribution", cases[i][0]};
        CHECK(run_package(tree, flags, 2) == 0);
        char *printed = pc_format("dist/%s-0.1.0-py3-none-any.whl\n", cases[i][1]);
        check_printed(printed);
        char *path = pc_format("%s/%s-0.1.0.dist-info/METADATA", tree, cases[i][1]);
        char *metadata = pc_format("Metadata-Version: 2.1\nName: %s\nVersion: 0.1.0\n", cases[i][0]);
        check_file(path, metadata, 0644);
        free(metadata);
        free(path);
        free(printed);
        free(tree);
    }
}

static void check_fails(const char *const *extra, size_t extra_len, int status, const char *message) {
    CHECK(run_package("failed", extra, extra_len) == status);
    CHECK_STRING(pc_error, message);
    check_printed("");
    /* The next case installs into an empty tree. */
    struct pc_list files = {0};
    if (test_exists("failed")) {
        test_tree("failed", &files);
    }
    for (size_t i = 0; i < files.len; i++) {
        char *path = pc_format("failed/%s", files.items[i]);
        CHECK(unlink(path) == 0);
        free(path);
    }
    pc_list_free(&files);
}

static void test_failures(void) {
    const char *twice[] = {"--py", "pkg/helper.py=a/b.py", "--py", "pkg/vector_add/__init__.py=a/./b.py"};
    check_fails(twice, 4, PC_FAILED, "two inputs install a/b.py");
    const char *over[] = {"--py", "pkg/helper.py=" EXTENSION_FILE, "--extension", "pkg/vector_add_ext.ext"};
    check_fails(over, 4, PC_FAILED, "two inputs install " EXTENSION_FILE);
    const char *metadata[] = {"--py", "pkg/helper.py=" INFO "/METADATA"};
    check_fails(metadata, 2, PC_FAILED, "two inputs install " INFO "/METADATA");

    const char *none[] = {"--extension", "pkg/none.ext"};
    check_fails(none, 2, PC_FAILED, "pkg/none.ext holds 0 files; an extension's directory holds one");
    const char *two[] = {"--extension", "pkg/two.ext"};
    check_fails(two, 2, PC_FAILED, "pkg/two.ext holds 2 files; an extension's directory holds one");
    const char *apart[] = {"--extension", "pkg/apart.ext"};
    check_fails(apart, 2, PC_FAILED, "pkg/apart.ext holds 2 files; an extension's directory holds one");
    const char *absent[] = {"--extension", "pkg/absent.ext"};
    check_fails(absent, 2, PC_FAILED, "cannot list pkg/absent.ext: No such file or directory");
    const char *unnamed[] = {"--extension", "pkg/unnamed.ext"};
    check_fails(unnamed, 2, PC_FAILED, "plain.so is not named as an extension module: "
                                       "<module>.cpython-<version>-x86_64-linux-gnu.so");
    const char *mixed[] = {"--extension", "pkg/vector_add_ext.ext", "--extension", "pkg/older.ext"};
    check_fails(mixed, 4, PC_FAILED, "older.cpython-312-x86_64-linux-gnu.so is built for CPython 312, "
                                     "and another extension for 313");

    const char *above[] = {"--py", "pkg/helper.py=../helper.py"};
    check_fails(above, 2, PC_USAGE, "../helper.py is not a path inside the installed tree");
    const char *comma[] = {"--py", "pkg/helper.py=a,b.py"};
    check_fails(comma, 2, PC_USAGE, "a,b.py holds a comma, a quote or a line break, "
                                    "which RECORD would have to quote");
    const char *no_dest[] = {"--py", "pkg/helper.py"};
    check_fails(no_dest, 2, PC_USAGE, "package: --py pkg/helper.py is not SRC=DEST");
    const char *missing[] = {"--py", "pkg/none.py=none.py"};
    check_fails(missing, 2, PC_FAILED, "cannot read pkg/none.py: No such file or directory");
    const char *requires[] = {"--requires", "torch\nName: other"};
    check_fails(requires, 2, PC_USAGE, "package: the requirement \"torch\nName: other\" holds a line break");
    const char *version[] = {"--version", "0.1-0"};
    check_fails(version, 2, PC_USAGE, "package: \"0.1-0\" is not a version a wheel's name can hold");
    const char *distributions[] = {"a/b", "", "-a", "a.", "_"};
    for (size_t i = 0; i < sizeof distributions / sizeof *distributions; i++) {
        const char *distribution[] = {"--distribution", distributions[i]};
        char *message = pc_format("package: \"%s\" is not a distribution's name", distributions[i]);
        check_fails(distribution, 2, PC_USAGE, message);
        free(message);
    }
    const char *unknown[] = {"--bogus", "x"};
    check_fails(unknown, 2, PC_USAGE, "package: unknown flag --bogus");
    const char *no_value[] = {"--py"};
    check_fails(no_value, 1, PC_USAGE, "package: --py needs a value");
}

/* The contents of the data file $DATA_<name>. */
static char *read_data(const char *name) {
    char *path = test_data(name);
    char *text = test_read(path, NULL);
    free(path);
    return text;
}

int main(void) {
    test_start("package_test");
    struct goldens goldens = {
        .metadata = read_data("METADATA"),
        .wheel = read_data("WHEEL"),
        .top_level = read_data("TOP_LEVEL"),
        .record = read_data("RECORD"),
    };
    char *dir = test_scratch();
    CHECK(chdir(dir) == 0);
    const char extension[] = "\177ELF, but for the test only\n\0\377\n";
    test_write("pkg/vector_add/__init__.py", "from vector_add_ext import vector_add\n", 38, 0600);
    test_write("pkg/vector_add/ops/add.py", "\"\"\"Adds.\"\"\"\n", 12, 0755);
    test_write("pkg/vector_add_ext.ext/" EXTENSION_FILE, extension, sizeof extension - 1, 0600);
    test_write("pkg/helper.py", "\n", 1, 0644);
    test_write("pkg/py.typed", "", 0, 0644);
    CHECK(pc_mkdirs("pkg/none.ext") == 0);
    test_write("pkg/two.ext/a.cpython-313-x86_64-linux-gnu.so", "a\n", 2, 0644);
    test_write("pkg/two.ext/b.cpython-313-x86_64-linux-gnu.so", "b\n", 2, 0644);
    test_write("pkg/nested.ext/acme/ops/_C.cpython-313-x86_64-linux-gnu.so", "nested\n", 7, 0600);
    test_write("pkg/apart.ext/acme/a.cpython-313-x86_64-linux-gnu.so", "a\n", 2, 0644);
    test_write("pkg/apart.ext/b.cpython-313-x86_64-linux-gnu.so", "b\n", 2, 0644);
    test_write("pkg/unnamed.ext/plain.so", "plain\n", 6, 0644);
    test_write("pkg/older.ext/older.cpython-312-x86_64-linux-gnu.so", "older\n", 6, 0644);
    /* The tree's modes do not depend on the umask. */
    umask(077);

    test_installed_tree(&goldens);
    test_nested();
    test_pure();
    test_file_names();
    test_failures();

    free(dir);
    free(goldens.record);
    free(goldens.top_level);
    free(goldens.wheel);
    free(goldens.metadata);
    test_passed();
    return 0;
}
