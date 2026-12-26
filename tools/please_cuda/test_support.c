#include "test_support.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* The name test_start gave, for the results file. */
static const char *test_name = "please_cuda_test";

/* The directory the test started in, which $RESULTS_FILE and every $DATA_
 * path are relative to, and $RESULTS_FILE made absolute, or NULL when it is
 * not set. test_start sets both, so a test may change directory after it. */
static char *start_dir = NULL;
static char *results_path = NULL;

/* Writes the results file, with failure as the one test case's failure, or
 * passing when failure is NULL. A results file that cannot be written ends
 * the test with status 1 and the reason on stderr. */
static void write_results(const char *failure) {
    if (!results_path) {
        return;
    }
    FILE *file = fopen(results_path, "w");
    if (!file) {
        fprintf(stderr, "cannot write the results file %s: %s\n", results_path, strerror(errno));
        exit(1);
    }
    fprintf(file, "<testsuites><testsuite name=\"%s\" tests=\"1\" failures=\"%d\"><testcase name=\"%s\">", test_name,
            failure ? 1 : 0, test_name);
    if (failure) {
        fputs("<failure message=\"", file);
        for (const char *c = failure; *c; c++) {
            if (*c == '&') {
                fputs("&amp;", file);
            } else if (*c == '<') {
                fputs("&lt;", file);
            } else if (*c == '>') {
                fputs("&gt;", file);
            } else if (*c == '"') {
                fputs("&quot;", file);
            } else if (*c == '\n') {
                fputs("&#10;", file);
            } else {
                fputc(*c, file);
            }
        }
        fputs("\"/>", file);
    }
    fputs("</testcase></testsuite></testsuites>\n", file);
    if (ferror(file) || fclose(file) != 0) {
        fprintf(stderr, "cannot write the results file %s\n", results_path);
        exit(1);
    }
}

/* Ends the test as failed: the failure goes to stderr and into the results
 * file, so it shows wherever the test ran. */
static void fail_test(const char *failure) {
    fprintf(stderr, "%s: %s\n", test_name, failure);
    write_results(failure);
    exit(1);
}

void test_start(const char *name) {
    test_name = name;
    start_dir = getcwd(NULL, 0);
    if (!start_dir) {
        fprintf(stderr, "%s: reading the working directory: %s\n", name, strerror(errno));
        exit(1);
    }
    const char *path = getenv("RESULTS_FILE");
    if (path && *path) {
        results_path = path[0] == '/' ? pc_strdup(path) : pc_format("%s/%s", start_dir, path);
    }
}

void test_passed(void) {
    write_results(NULL);
    printf("%s: ok\n", test_name);
}

void test_check(int ok, const char *file, int line, const char *what) {
    if (!ok) {
        fail_test(pc_format("%s:%d: check failed: %s", file, line, what));
    }
}

void test_check_string(const char *got, const char *want, const char *file, int line, const char *what) {
    if (!got || strcmp(got, want) != 0) {
        fail_test(pc_format("%s:%d: %s\n--- got\n%s\n--- want\n%s", file, line, what, got ? got : "(null)", want));
    }
}

char *test_data(const char *name) {
    char *variable = pc_format("DATA_%s", name);
    const char *path = getenv(variable);
    if (!path || !*path) {
        fail_test(pc_format("%s is not set: the test's data file %s is missing", variable, name));
    }
    free(variable);
    return path[0] == '/' ? pc_strdup(path) : pc_format("%s/%s", start_dir, path);
}

char *test_scratch(void) {
    const char *tmp = getenv("TMPDIR");
    char *pattern = pc_format("%s/please_cuda_test.XXXXXX", tmp && *tmp ? tmp : "/tmp");
    if (!mkdtemp(pattern)) {
        fail_test(pc_format("making a scratch directory %s: %s", pattern, strerror(errno)));
    }
    char *resolved = realpath(pattern, NULL);
    if (!resolved) {
        fail_test(pc_format("resolving %s: %s", pattern, strerror(errno)));
    }
    free(pattern);
    return resolved;
}

char *test_read(const char *path, size_t *len) {
    char *text = NULL;
    size_t text_len = 0;
    if (pc_read_file(path, &text, &text_len) != 0) {
        fail_test(pc_error);
    }
    if (len) {
        *len = text_len;
    }
    return text;
}

void test_write(const char *path, const char *data, size_t len, int mode) {
    char *dir = pc_directory_of(path);
    if (pc_mkdirs(dir) != 0) {
        fail_test(pc_error);
    }
    free(dir);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, mode);
    if (fd < 0 || fchmod(fd, (mode_t)mode) != 0 || write(fd, data, len) != (ssize_t)len || close(fd) != 0) {
        fail_test(pc_format("writing %s: %s", path, strerror(errno)));
    }
}

int test_exists(const char *path) {
    struct stat info;
    return lstat(path, &info) == 0;
}

char *test_join(const struct pc_list *list) {
    size_t len = 0;
    for (size_t i = 0; i < list->len; i++) {
        len += strlen(list->items[i]) + 1;
    }
    char *joined = pc_alloc(len + 1);
    size_t at = 0;
    for (size_t i = 0; i < list->len; i++) {
        size_t item_len = strlen(list->items[i]);
        memcpy(joined + at, list->items[i], item_len);
        at += item_len;
        joined[at++] = '\n';
    }
    joined[at] = '\0';
    return joined;
}

static int compare_strings(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static void add_tree(const char *dir, const char *relative, struct pc_list *paths) {
    char *path = relative ? pc_format("%s/%s", dir, relative) : pc_strdup(dir);
    DIR *entries = opendir(path);
    if (!entries) {
        fail_test(pc_format("listing %s: %s", path, strerror(errno)));
    }
    for (struct dirent *entry = readdir(entries); entry; entry = readdir(entries)) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        char *child = relative ? pc_format("%s/%s", relative, entry->d_name) : pc_strdup(entry->d_name);
        char *child_path = pc_format("%s/%s", dir, child);
        struct stat info;
        if (lstat(child_path, &info) != 0) {
            fail_test(pc_format("reading %s: %s", child_path, strerror(errno)));
        }
        if (S_ISDIR(info.st_mode)) {
            add_tree(dir, child, paths);
            free(child);
        } else {
            pc_list_take(paths, child);
        }
        free(child_path);
    }
    if (closedir(entries) != 0) {
        fail_test(pc_format("listing %s: %s", path, strerror(errno)));
    }
    free(path);
}

void test_tree(const char *dir, struct pc_list *paths) {
    add_tree(dir, NULL, paths);
    if (paths->len > 1) {
        qsort(paths->items, paths->len, sizeof *paths->items, compare_strings);
    }
}

/* Installs the fake compiler as root/bin/<name>, with its fixture and the one
 * header it has in root/include. */
static void install_compiler(const char *root, const char *name, const char *header, const char *text) {
    struct {
        const char *data;
        char *path;
        int mode;
    } files[] = {
        {"FAKE_COMPILER", pc_format("%s/bin/%s", root, name), 0755},
        {"FIXTURE", pc_format("%s/fixture.o", root), 0644},
    };
    for (size_t i = 0; i < sizeof files / sizeof *files; i++) {
        size_t len = 0;
        char *source = test_data(files[i].data);
        char *bytes = test_read(source, &len);
        test_write(files[i].path, bytes, len, files[i].mode);
        free(bytes);
        free(source);
        free(files[i].path);
    }
    char *path = pc_format("%s/include/%s", root, header);
    test_write(path, text, strlen(text), 0644);
    free(path);
}

void test_compilers(const char *dir, const char *device, const char *macros, struct test_compilers *compilers) {
    compilers->device = device;
    compilers->toolkit = pc_format("%s/toolkit", dir);
    compilers->host_root = pc_format("%s/host", dir);
    compilers->host = pc_format("%s/bin/c++", compilers->host_root);
    install_compiler(compilers->toolkit, "nvcc", "cuda_runtime.h", "#pragma once\n");
    install_compiler(compilers->host_root, "c++", "cstdio", "// cstdio\n");
    char *path = pc_format("%s/bin/macros", compilers->host_root);
    test_write(path, macros, strlen(macros), 0644);
    free(path);
}

void test_compilers_free(struct test_compilers *compilers) {
    free(compilers->toolkit);
    free(compilers->host_root);
    free(compilers->host);
}

int test_run(int (*command)(int, char **), const struct test_compilers *compilers, const char *const *args,
             size_t len) {
    struct pc_list argv = {0};
    const char *flags[] = {
        "--toolkit",       compilers->toolkit, "--device-compiler", compilers->device,
        "--host-compiler", compilers->host,    "--host-root",       compilers->host_root,
    };
    for (size_t i = 0; i < sizeof flags / sizeof *flags; i++) {
        pc_list_add(&argv, flags[i]);
    }
    for (size_t i = 0; i < len; i++) {
        pc_list_add(&argv, args[i]);
    }
    int status = command((int)argv.len, argv.items);
    pc_list_free(&argv);
    return status;
}

char *test_log(const char *tmp) {
    char *path = pc_format("%s/compiler.log", tmp);
    char *text = test_exists(path) ? test_read(path, NULL) : pc_strdup("");
    test_write(path, "", 0, 0644);
    free(path);
    return text;
}
