/*
 * What please_cuda's tests share: a check that stops the test at the first
 * failure, the test's data files, and scratch files.
 */
#ifndef PLEASE_CUDA_TEST_SUPPORT_H
#define PLEASE_CUDA_TEST_SUPPORT_H

#include <stddef.h>

#include "please_cuda.h"

/* CHECK stops the test with exit status 1, naming the check, when condition
 * is false. */
#define CHECK(condition) test_check((condition), __FILE__, __LINE__, #condition)

/* CHECK_STRING compares two strings, printing both when they differ. */
#define CHECK_STRING(got, want) test_check_string((got), (want), __FILE__, __LINE__, #got)

void test_check(int ok, const char *file, int line, const char *what);
void test_check_string(const char *got, const char *want, const char *file, int line, const char *what);

/* test_start names the test in its results and records the directory it
 * started in, which $RESULTS_FILE and every $DATA_ path may be relative to;
 * call it first, before any chdir. A failure from here on is printed to
 * stderr and written to the results. */
void test_start(const char *name);
/* test_passed records that every check passed; call it last. Results go to
 * $RESULTS_FILE, as JUnit XML, where Please reads them; run by hand, with no
 * $RESULTS_FILE, the exit status is the result. */
void test_passed(void);

/* test_data is the absolute path of a named data file, $DATA_<NAME>, for the
 * caller to free. */
char *test_data(const char *name);
/* test_scratch makes a new empty directory, absolute and resolved, under
 * $TMPDIR (or /tmp). */
char *test_scratch(void);
/* test_read reads a whole file, NUL-terminated; len may be NULL. */
char *test_read(const char *path, size_t *len);
/* test_write writes a file, making its directories, with the given mode. */
void test_write(const char *path, const char *data, size_t len, int mode);
/* test_exists is whether path exists, without following a final symlink. */
int test_exists(const char *path);
/* test_join is a list's items each followed by a line break. */
char *test_join(const struct pc_list *list);
/* test_tree lists every file below dir, as paths relative to it, sorted. */
void test_tree(const char *dir, struct pc_list *paths);

/* The compilers a test runs please_cuda with, and what --device-compiler is
 * given. */
struct test_compilers {
    char *toolkit;
    const char *device;
    char *host_root;
    char *host;
};

/* What the pinned gcc and the pinned clang each say when asked for the macros
 * they predefine, cut to the lines that tell them apart. */
#define TEST_GCC_MACROS "#define __GNUC__ 14\n#define __GNUC_MINOR__ 3\n"
#define TEST_CLANG_MACROS "#define __clang__ 1\n#define __clang_major__ 23\n#define __GNUC__ 4\n"

/* test_compilers makes a fake toolkit in dir/toolkit and a fake host compiler,
 * which predefines macros, in dir/host. The toolkit's bin/nvcc and the host
 * compiler's bin/c++ are $DATA_FAKE_COMPILER, and beside each bin/ are
 * fixture.o, the object it writes ($DATA_FIXTURE), and one header in
 * include/. */
void test_compilers(const char *dir, const char *device, const char *macros, struct test_compilers *compilers);
void test_compilers_free(struct test_compilers *compilers);
/* test_run runs a subcommand with the flags that name compilers, then args. */
int test_run(int (*command)(int, char **), const struct test_compilers *compilers, const char *const *args,
             size_t len);
/* test_log is every run of the fake compiler since the last call, a line
 * each, from tmp, its $TMPDIR; it empties the log. */
char *test_log(const char *tmp);

#endif
