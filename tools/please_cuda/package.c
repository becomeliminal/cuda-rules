/*
 * please_cuda package: writes a Python package as an installer leaves it in
 * site-packages: its sources, its extension modules, and the
 * <distribution>-<version>.dist-info directory of PEP 376 and PEP 427. It
 * names the wheel of that tree, which the build definition zips.
 */
#include "please_cuda.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define LETTERS_AND_DIGITS "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"

/* What package's flags give. */
struct options {
    const char *distribution;
    const char *version;
    const char *out_tree;
    const char *out_wheel_dir;
    struct pc_list py;
    struct pc_list extensions;
    struct pc_list requires;
};

/* The tree being written: its directory, and the path below it of every file
 * written so far. */
struct tree {
    const char *dir;
    struct pc_list files;
};

/* Parses package's flags; every flag takes a value. */
static int parse_flags(int argc, char **argv, struct options *options) {
    for (int i = 0; i < argc; i += 2) {
        const char *flag = argv[i];
        if (i + 1 >= argc) {
            return pc_fail(PC_USAGE, "package: %s needs a value", flag);
        }
        const char *value = argv[i + 1];
        if (strcmp(flag, "--distribution") == 0) {
            options->distribution = value;
        } else if (strcmp(flag, "--version") == 0) {
            options->version = value;
        } else if (strcmp(flag, "--out-tree") == 0) {
            options->out_tree = value;
        } else if (strcmp(flag, "--out-wheel-dir") == 0) {
            options->out_wheel_dir = value;
        } else if (strcmp(flag, "--py") == 0) {
            pc_list_add(&options->py, value);
        } else if (strcmp(flag, "--extension") == 0) {
            pc_list_add(&options->extensions, value);
        } else if (strcmp(flag, "--requires") == 0) {
            pc_list_add(&options->requires, value);
        } else {
            return pc_fail(PC_USAGE, "package: unknown flag %s", flag);
        }
    }
    if (!options->distribution || !options->version || !options->out_tree || !options->out_wheel_dir) {
        return pc_fail(PC_USAGE, "package needs --distribution, --version, --out-tree and --out-wheel-dir");
    }
    /* A name begins and ends with a letter or a digit. */
    size_t distribution_len = strlen(options->distribution);
    if (distribution_len == 0 || strspn(options->distribution, LETTERS_AND_DIGITS "-_.") != distribution_len ||
        strchr("-_.", options->distribution[0]) || strchr("-_.", options->distribution[distribution_len - 1])) {
        return pc_fail(PC_USAGE, "package: \"%s\" is not a distribution's name", options->distribution);
    }
    /* In a wheel's name a "-" separates one part from the next. */
    if (!*options->version || strspn(options->version, LETTERS_AND_DIGITS "_.!+") != strlen(options->version)) {
        return pc_fail(PC_USAGE, "package: \"%s\" is not a version a wheel's name can hold", options->version);
    }
    for (size_t i = 0; i < options->requires.len; i++) {
        if (strpbrk(options->requires.items[i], "\r\n")) {
            return pc_fail(PC_USAGE, "package: the requirement \"%s\" holds a line break", options->requires.items[i]);
        }
    }
    return 0;
}

/* Writes data into the tree at path, which no file of the tree has yet. */
static int install(struct tree *tree, const char *path, const char *data, size_t len, mode_t mode) {
    char *dest = pc_normalise(path);
    int status = 0;
    if (path[0] == '/' || strcmp(dest, ".") == 0 || strcmp(dest, "..") == 0 || strncmp(dest, "../", 3) == 0) {
        status = pc_fail(PC_USAGE, "%s is not a path inside the installed tree", path);
    } else if (strpbrk(dest, ",\"\r\n")) {
        /* RECORD is CSV. */
        status = pc_fail(PC_USAGE, "%s holds a comma, a quote or a line break, which RECORD would have to quote",
                         path);
    }
    for (size_t i = 0; !status && i < tree->files.len; i++) {
        if (strcmp(tree->files.items[i], dest) == 0) {
            status = pc_fail(PC_FAILED, "two inputs install %s", dest);
        }
    }
    if (!status) {
        char *file = pc_format("%s/%s", tree->dir, dest);
        char *parent = pc_directory_of(file);
        status = pc_mkdirs(parent);
        if (!status) {
            status = pc_write_file(file, data, len);
        }
        if (!status && chmod(file, mode) != 0) {
            status = pc_fail(PC_FAILED, "cannot write %s: %s", file, strerror(errno));
        }
        free(parent);
        free(file);
    }
    if (!status) {
        pc_list_add(&tree->files, dest);
    }
    free(dest);
    return status;
}

/* Copies the file at from into the tree at path. */
static int install_copy(struct tree *tree, const char *path, const char *from, mode_t mode) {
    char *data = NULL;
    size_t len = 0;
    int status = pc_read_file(from, &data, &len);
    if (!status) {
        status = install(tree, path, data, len, mode);
    }
    free(data);
    return status;
}

/* Writes lines into the tree at path, each ended by a line break. */
static int install_lines(struct tree *tree, const char *path, const struct pc_list *lines) {
    size_t len = 0;
    for (size_t i = 0; i < lines->len; i++) {
        len += strlen(lines->items[i]) + 1;
    }
    char *text = pc_alloc(len);
    size_t n = 0;
    for (size_t i = 0; i < lines->len; i++) {
        size_t line_len = strlen(lines->items[i]);
        memcpy(text + n, lines->items[i], line_len);
        n += line_len;
        text[n++] = '\n';
    }
    int status = install(tree, path, text, n, 0644);
    free(text);
    return status;
}

/* Installs one --py SRC=DEST, and adds the module it is, or the package it is
 * in, to top_level. */
static int install_source(struct tree *tree, const char *mapping, struct pc_list *top_level) {
    const char *equals = strchr(mapping, '=');
    if (!equals || equals == mapping || !equals[1]) {
        return pc_fail(PC_USAGE, "package: --py %s is not SRC=DEST", mapping);
    }
    char *src = pc_format("%.*s", (int)(equals - mapping), mapping);
    char *dest = pc_normalise(equals + 1);
    int status = install_copy(tree, dest, src, 0644);
    size_t len = strlen(dest);
    if (!status && len > 3 && strcmp(dest + len - 3, ".py") == 0) {
        const char *slash = strchr(dest, '/');
        size_t module_len = slash ? (size_t)(slash - dest) : len - 3;
        pc_list_take(top_level, pc_format("%.*s", (int)module_len, dest));
    }
    free(dest);
    free(src);
    return status;
}

/* The name of the one file an extension's directory holds. */
static int only_file(const char *dir, char **file) {
    DIR *entries = opendir(dir);
    if (!entries) {
        return pc_fail(PC_FAILED, "cannot list %s: %s", dir, strerror(errno));
    }
    struct pc_list names = {0};
    int status = 0;
    errno = 0;
    for (struct dirent *entry = readdir(entries); entry; entry = readdir(entries)) {
        if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0) {
            pc_list_add(&names, entry->d_name);
        }
        errno = 0;
    }
    if (errno != 0) {
        status = pc_fail(PC_FAILED, "cannot list %s: %s", dir, strerror(errno));
    }
    if (closedir(entries) != 0 && !status) {
        status = pc_fail(PC_FAILED, "cannot list %s: %s", dir, strerror(errno));
    }
    if (!status && names.len != 1) {
        status = pc_fail(PC_FAILED, "%s holds %zu files; an extension's directory holds one", dir, names.len);
    }
    if (!status) {
        *file = pc_strdup(names.items[0]);
    }
    pc_list_free(&names);
    return status;
}

/* Installs the extension module in dir at the top of the tree, and adds its
 * name to top_level. *version is the CPython every extension is built for. */
static int install_extension(struct tree *tree, const char *dir, struct pc_list *top_level, char **version) {
    char *file = NULL;
    char *module = NULL;
    char *built_for = NULL;
    int status = only_file(dir, &file);
    if (!status) {
        status = pc_python_parse_extension_file(file, &module, &built_for);
    }
    if (!status && *version && strcmp(*version, built_for) != 0) {
        status = pc_fail(PC_FAILED, "%s is built for CPython %s, and another extension for %s", file, built_for,
                         *version);
    }
    if (!status) {
        char *from = pc_format("%s/%s", dir, file);
        status = install_copy(tree, file, from, 0755);
        free(from);
    }
    if (!status) {
        pc_list_take(top_level, module);
        module = NULL;
        free(*version);
        *version = built_for;
        built_for = NULL;
    }
    free(built_for);
    free(module);
    free(file);
    return status;
}

/* A digest in base64's URL-safe alphabet, without padding, as RECORD has it. */
static char *base64(const unsigned char digest[PC_SHA256_SIZE]) {
    static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    char *text = pc_alloc(PC_SHA256_SIZE * 4 / 3 + 2);
    size_t n = 0;
    unsigned bits = 0;
    int held = 0;
    for (size_t i = 0; i < PC_SHA256_SIZE; i++) {
        bits = (bits << 8 | digest[i]) & 0xffff;
        held += 8;
        while (held >= 6) {
            held -= 6;
            text[n++] = alphabet[bits >> held & 0x3f];
        }
    }
    if (held > 0) {
        text[n++] = alphabet[bits << (6 - held) & 0x3f];
    }
    text[n] = '\0';
    return text;
}

/* Writes RECORD: a line for every other file of the tree, sorted by path, and
 * one for itself, with no hash or size. */
static int install_record(struct tree *tree, const char *path) {
    struct pc_list lines = {0};
    int status = 0;
    pc_list_sort(&tree->files);
    for (size_t i = 0; !status && i < tree->files.len; i++) {
        char *file = pc_format("%s/%s", tree->dir, tree->files.items[i]);
        char *data = NULL;
        size_t len = 0;
        status = pc_read_file(file, &data, &len);
        if (!status) {
            unsigned char digest[PC_SHA256_SIZE];
            pc_sha256((const unsigned char *)data, len, digest);
            char *hash = base64(digest);
            pc_list_take(&lines, pc_format("%s,sha256=%s,%zu", tree->files.items[i], hash, len));
            free(hash);
        }
        free(data);
        free(file);
    }
    if (!status) {
        pc_list_take(&lines, pc_format("%s,,", path));
        status = install_lines(tree, path, &lines);
    }
    pc_list_free(&lines);
    return status;
}

/* Writes the dist-info directory, called info, RECORD last. */
static int install_info(struct tree *tree, const struct options *options, const char *info, const char *tag,
                        struct pc_list *top_level) {
    struct pc_list metadata = {0};
    pc_list_add(&metadata, "Metadata-Version: 2.1");
    pc_list_take(&metadata, pc_format("Name: %s", options->distribution));
    pc_list_take(&metadata, pc_format("Version: %s", options->version));
    for (size_t i = 0; i < options->requires.len; i++) {
        pc_list_take(&metadata, pc_format("Requires-Dist: %s", options->requires.items[i]));
    }
    char *path = pc_format("%s/METADATA", info);
    int status = install_lines(tree, path, &metadata);
    free(path);
    pc_list_free(&metadata);

    if (!status) {
        struct pc_list wheel = {0};
        pc_list_add(&wheel, "Wheel-Version: 1.0");
        pc_list_add(&wheel, "Generator: please_cuda");
        pc_list_take(&wheel, pc_format("Root-Is-Purelib: %s", options->extensions.len > 0 ? "false" : "true"));
        pc_list_take(&wheel, pc_format("Tag: %s", tag));
        path = pc_format("%s/WHEEL", info);
        status = install_lines(tree, path, &wheel);
        free(path);
        pc_list_free(&wheel);
    }
    if (!status) {
        struct pc_list unique = {0};
        pc_list_sort(top_level);
        for (size_t i = 0; i < top_level->len; i++) {
            if (i == 0 || strcmp(top_level->items[i], top_level->items[i - 1]) != 0) {
                pc_list_add(&unique, top_level->items[i]);
            }
        }
        path = pc_format("%s/top_level.txt", info);
        status = install_lines(tree, path, &unique);
        free(path);
        pc_list_free(&unique);
    }
    if (!status) {
        path = pc_format("%s/RECORD", info);
        status = install_record(tree, path);
        free(path);
    }
    return status;
}

/* A distribution's name as the names of its wheel and its dist-info directory
 * have it: in lower case, each run of "-", "_" and "." one "_". */
static char *file_name_of(const char *distribution) {
    char *name = pc_strdup(distribution);
    size_t n = 0;
    for (const char *c = distribution; *c; c++) {
        if (!strchr("-_.", *c)) {
            name[n++] = *c >= 'A' && *c <= 'Z' ? (char)(*c - 'A' + 'a') : *c;
        } else if (n == 0 || name[n - 1] != '_') {
            name[n++] = '_';
        }
    }
    name[n] = '\0';
    return name;
}

int pc_package(int argc, char **argv) {
    struct options options = {0};
    struct tree tree = {0};
    struct pc_list top_level = {0};
    char *version = NULL;

    int status = parse_flags(argc, argv, &options);
    if (!status) {
        tree.dir = options.out_tree;
        status = pc_mkdirs(options.out_tree);
    }
    for (size_t i = 0; !status && i < options.py.len; i++) {
        status = install_source(&tree, options.py.items[i], &top_level);
    }
    for (size_t i = 0; !status && i < options.extensions.len; i++) {
        status = install_extension(&tree, options.extensions.items[i], &top_level, &version);
    }
    if (!status) {
        status = pc_mkdirs(options.out_wheel_dir);
    }
    if (!status) {
        char *distribution = file_name_of(options.distribution);
        char *info = pc_format("%s-%s.dist-info", distribution, options.version);
        char *tag = pc_python_wheel_tag(version);
        status = install_info(&tree, &options, info, tag, &top_level);
        if (!status && (printf("%s/%s-%s-%s.whl\n", options.out_wheel_dir, distribution, options.version, tag) < 0 ||
                        fflush(stdout) != 0)) {
            status = pc_fail(PC_FAILED, "cannot write the wheel's path: %s", strerror(errno));
        }
        free(tag);
        free(info);
        free(distribution);
    }

    free(version);
    pc_list_free(&top_level);
    pc_list_free(&tree.files);
    pc_list_free(&options.py);
    pc_list_free(&options.extensions);
    pc_list_free(&options.requires);
    return status;
}
