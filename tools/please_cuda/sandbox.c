/*
 * Finding files in the sandbox, the working directory. The toolkit and the
 * host compiler are left out: they are tools, but on remote execution their
 * directories are in the sandbox with the inputs.
 */
#include "please_cuda.h"

#include <dirent.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* The directories of the tools: the toolkit's and the host compiler's. */
#define TOOLS 2

static int is_tool(const struct stat *info, const struct stat *tools) {
    for (size_t i = 0; tools && i < TOOLS; i++) {
        if (info->st_dev == tools[i].st_dev && info->st_ino == tools[i].st_ino) {
            return 1;
        }
    }
    return 0;
}

/* Appends the files below dir to files, as pc_find_files describes. tools is
 * NULL when no directory is left out. */
static int find_below(const char *dir, const char *suffix, const struct stat *tools, struct pc_list *files) {
    DIR *entries = opendir(dir);
    if (!entries) {
        return pc_fail(PC_FAILED, "cannot list %s: %s", dir, strerror(errno));
    }
    size_t suffix_len = strlen(suffix);
    int status = 0;
    while (!status) {
        errno = 0;
        struct dirent *entry = readdir(entries);
        if (!entry) {
            if (errno != 0) {
                status = pc_fail(PC_FAILED, "cannot list %s: %s", dir, strerror(errno));
            }
            break;
        }
        const char *name = entry->d_name;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
            continue;
        }
        char *path = strcmp(dir, ".") == 0 ? pc_strdup(name) : pc_format("%s/%s", dir, name);
        size_t len = strlen(name);
        int named = len > suffix_len && strcmp(name + len - suffix_len, suffix) == 0;
        struct stat info;
        if (lstat(path, &info) != 0) {
            status = pc_fail(PC_FAILED, "cannot read %s: %s", path, strerror(errno));
        } else if (S_ISDIR(info.st_mode)) {
            if (!is_tool(&info, tools)) {
                status = find_below(path, suffix, tools, files);
            }
        } else if (named) {
            if (stat(path, &info) != 0) {
                status = pc_fail(PC_FAILED, "cannot read %s: %s", path, strerror(errno));
            } else if (S_ISREG(info.st_mode)) {
                pc_list_add(files, path);
            }
        }
        free(path);
    }
    if (closedir(entries) != 0 && !status) {
        status = pc_fail(PC_FAILED, "cannot list %s: %s", dir, strerror(errno));
    }
    return status;
}

int pc_find_files(const char *dir, const char *suffix, const struct pc_toolchain *toolchain, struct pc_list *files) {
    if (!toolchain) {
        return find_below(dir, suffix, NULL, files);
    }
    const char *paths[TOOLS] = {toolchain->toolkit, toolchain->host_root};
    struct stat tools[TOOLS];
    for (size_t i = 0; i < TOOLS; i++) {
        if (stat(paths[i], &tools[i]) != 0) {
            return pc_fail(PC_FAILED, "cannot read %s: %s", paths[i], strerror(errno));
        }
    }
    return find_below(dir, suffix, tools, files);
}

int pc_find_device_libs(const struct pc_list *dirs, const struct pc_toolchain *toolchain, struct pc_list *files) {
    int status = 0;
    for (size_t i = 0; !status && i < dirs->len; i++) {
        struct pc_list libs = {0};
        status = pc_find_files(dirs->items[i], "", toolchain, &libs);
        pc_list_sort(&libs);
        for (size_t j = 0; !status && j < libs.len; j++) {
            pc_list_add(files, libs.items[j]);
        }
        pc_list_free(&libs);
    }
    return status;
}

/* What a file holds: two files with equal contents hold the same bytes. */
struct contents {
    size_t len;
    unsigned char digest[PC_SHA256_SIZE];
};

static int compare_lengths(const void *a, const void *b) {
    size_t x = ((const struct contents *)a)->len;
    size_t y = ((const struct contents *)b)->len;
    return (x > y) - (x < y);
}

static int compare_contents(const void *a, const void *b) {
    int lengths = compare_lengths(a, b);
    return lengths ? lengths
                   : memcmp(((const struct contents *)a)->digest, ((const struct contents *)b)->digest, PC_SHA256_SIZE);
}

static int read_contents(const char *path, struct contents *contents) {
    char *text = NULL;
    int status = pc_read_file(path, &text, &contents->len);
    if (!status) {
        pc_sha256((const unsigned char *)text, contents->len, contents->digest);
    }
    free(text);
    return status;
}

int pc_find_identical(const struct pc_list *included, const struct pc_toolchain *toolchain,
                      struct pc_list *identical) {
    struct contents *contents = pc_alloc(included->len * sizeof *contents);
    struct pc_list files = {0};
    int status = 0;
    for (size_t i = 0; !status && i < included->len; i++) {
        status = read_contents(included->items[i], &contents[i]);
    }
    if (!status) {
        qsort(contents, included->len, sizeof *contents, compare_contents);
        status = pc_find_files(".", "", toolchain, &files);
    }
    for (size_t i = 0; !status && i < files.len; i++) {
        struct stat info;
        if (stat(files.items[i], &info) != 0) {
            status = pc_fail(PC_FAILED, "cannot read %s: %s", files.items[i], strerror(errno));
            break;
        }
        /* An empty file holds no #pragma once, so gcc never leaves one out.
         * Only a file as long as a header included is read. */
        struct contents file = {.len = (size_t)info.st_size};
        if (file.len == 0 || !bsearch(&file, contents, included->len, sizeof *contents, compare_lengths)) {
            continue;
        }
        status = read_contents(files.items[i], &file);
        if (!status && bsearch(&file, contents, included->len, sizeof *contents, compare_contents)) {
            pc_list_add(identical, files.items[i]);
        }
    }
    pc_list_free(&files);
    free(contents);
    return status;
}
