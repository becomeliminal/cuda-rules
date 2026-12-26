/*
 * please_cuda scan: runs the preprocessor over one source with the flags it
 * compiles with, and writes the mirror, a directory holding a copy of every
 * file the compile may read at its path in the sandbox, and the compile's
 * arguments in .please_cuda/argv. The compile then runs inside the mirror, so
 * its inputs are exactly the headers the source includes, and any file that
 * holds the same bytes as one (pc_find_identical).
 */
#include "please_cuda.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* The directory in the mirror that holds what is not a copied file. */
#define MIRROR_META ".please_cuda"

static int is_blank(char c) {
    return c == ' ' || c == '\t';
}

/* Appends the prerequisites of one rule, text[start, end), to paths. */
static int parse_rule(const char *src, const char *text, size_t start, size_t end, size_t line,
                      struct pc_list *paths) {
    size_t i = start;
    while (i < end && is_blank(text[i])) {
        i++;
    }
    if (i == end) {
        return 0;
    }
    /* The targets end at the first unescaped colon followed by a blank or
     * the end of the rule. */
    size_t colon = end;
    for (; i < end; i++) {
        if (text[i] == '\\') {
            i++;
        } else if (text[i] == ':' && (i + 1 == end || is_blank(text[i + 1]))) {
            colon = i;
            break;
        }
    }
    if (colon == end) {
        return pc_fail(PC_FAILED, "%s: the depfile's rule on line %zu has no ':'", src, line);
    }
    i = colon + 1;
    char *path = pc_alloc(end - start + 1);
    while (i < end) {
        while (i < end && is_blank(text[i])) {
            i++;
        }
        size_t len = 0;
        while (i < end && !is_blank(text[i])) {
            if (text[i] == '\\' && i + 1 < end && (is_blank(text[i + 1]) || text[i + 1] == '#')) {
                path[len++] = text[i + 1];
                i += 2;
            } else if (text[i] == '$' && i + 1 < end && text[i + 1] == '$') {
                path[len++] = '$';
                i += 2;
            } else {
                path[len++] = text[i++];
            }
        }
        if (len > 0) {
            path[len] = '\0';
            pc_list_add(paths, path);
        }
    }
    free(path);
    return 0;
}

int pc_depfile_parse(const char *src, const char *text, size_t len, struct pc_list *paths) {
    /* A backslash before a line end continues the rule on the next line. */
    char *joined = pc_alloc(len + 1);
    size_t n = 0;
    for (size_t i = 0; i < len; i++) {
        if (text[i] == '\\' && i + 1 < len && text[i + 1] == '\n') {
            joined[n++] = ' ';
            i++;
        } else if (text[i] == '\\' && i + 2 < len && text[i + 1] == '\r' && text[i + 2] == '\n') {
            joined[n++] = ' ';
            i += 2;
        } else {
            joined[n++] = text[i];
        }
    }
    int status = 0;
    size_t line = 1;
    size_t start = 0;
    for (size_t i = 0; i <= n && status == 0; i++) {
        if (i == n || joined[i] == '\n') {
            size_t end = i;
            if (end > start && joined[end - 1] == '\r') {
                end--;
            }
            status = parse_rule(src, joined, start, end, line, paths);
            start = i + 1;
            line++;
        }
    }
    free(joined);
    return status;
}

char *pc_normalise(const char *path) {
    size_t len = strlen(path);
    char *out = pc_alloc(len + 2);
    size_t n = 0;
    int absolute = path[0] == '/';
    if (absolute) {
        out[n++] = '/';
    }
    /* out[base, n) holds the components kept so far, joined by slashes. */
    size_t base = n;
    const char *p = path;
    while (*p) {
        while (*p == '/') {
            p++;
        }
        if (!*p) {
            break;
        }
        const char *component = p;
        while (*p && *p != '/') {
            p++;
        }
        size_t component_len = (size_t)(p - component);
        if (component_len == 1 && component[0] == '.') {
            continue;
        }
        if (component_len == 2 && component[0] == '.' && component[1] == '.') {
            if (n > base) {
                size_t last = n;
                while (last > base && out[last - 1] != '/') {
                    last--;
                }
                int last_is_up = n - last == 2 && out[last] == '.' && out[last + 1] == '.';
                if (!last_is_up) {
                    n = last > base ? last - 1 : base;
                    continue;
                }
            } else if (absolute) {
                continue;
            }
        }
        if (n > base) {
            out[n++] = '/';
        }
        memcpy(out + n, component, component_len);
        n += component_len;
    }
    if (n == 0) {
        out[n++] = '.';
    }
    out[n] = '\0';
    return out;
}

int pc_absolute(const char *path, char **absolute) {
    if (path[0] == '/') {
        *absolute = pc_normalise(path);
        return 0;
    }
    size_t size = 256;
    char *cwd = pc_alloc(size);
    while (!getcwd(cwd, size)) {
        if (errno != ERANGE) {
            free(cwd);
            return pc_fail(PC_FAILED, "cannot read the working directory: %s", strerror(errno));
        }
        size *= 2;
        cwd = pc_realloc(cwd, size);
    }
    char *joined = pc_format("%s/%s", cwd, path);
    *absolute = pc_normalise(joined);
    free(joined);
    free(cwd);
    return 0;
}

int pc_relative(const char *path, char **relative) {
    char *from = NULL;
    char *to = NULL;
    int status = pc_absolute(".", &from);
    if (!status) {
        status = pc_absolute(path, &to);
    }
    if (status) {
        free(from);
        return status;
    }
    /* The longest directory that holds both. */
    size_t shared = 0;
    size_t i = 0;
    while (from[i] && from[i] == to[i]) {
        i++;
        if ((from[i] == '/' || from[i] == '\0') && (to[i] == '/' || to[i] == '\0')) {
            shared = i;
        }
    }
    char *joined = pc_strdup("");
    for (const char *p = from + shared; *p;) {
        while (*p == '/') {
            p++;
        }
        if (*p) {
            char *up = pc_format("../%s", joined);
            free(joined);
            joined = up;
        }
        while (*p && *p != '/') {
            p++;
        }
    }
    const char *rest = to + shared;
    while (*rest == '/') {
        rest++;
    }
    char *whole = pc_format("%s%s", joined, rest);
    *relative = pc_normalise(whole);
    free(whole);
    free(joined);
    free(to);
    free(from);
    return 0;
}

char *pc_directory_of(const char *path) {
    const char *slash = strrchr(path, '/');
    if (!slash) {
        return pc_strdup(".");
    }
    if (slash == path) {
        return pc_strdup("/");
    }
    return pc_format("%.*s", (int)(slash - path), path);
}

/* Whether path is dir or below it; both absolute and normalised. */
static int is_under(const char *path, const char *dir) {
    if (strcmp(dir, "/") == 0) {
        return path[0] == '/';
    }
    size_t len = strlen(dir);
    return strncmp(path, dir, len) == 0 && (path[len] == '\0' || path[len] == '/');
}

int pc_classify(const char *src, const char *path, const char *root, const char *toolkit, const char *host_root,
                enum pc_place *place, char **relative) {
    *relative = NULL;
    char *normal = pc_normalise(path);
    char *absolute = normal;
    if (path[0] != '/') {
        if (strcmp(normal, "..") == 0 || strncmp(normal, "../", 3) == 0) {
            free(normal);
            return pc_fail(PC_FAILED, "%s: %s is outside the sandbox", src, path);
        }
        char *joined = pc_format("%s/%s", root, normal);
        absolute = pc_normalise(joined);
        free(joined);
        free(normal);
    }
    int status = 0;
    if (is_under(absolute, toolkit)) {
        *place = PC_TOOLKIT;
    } else if (is_under(absolute, host_root)) {
        *place = PC_HOST;
    } else if (is_under(absolute, root)) {
        if (strcmp(absolute, root) == 0) {
            status = pc_fail(PC_FAILED, "%s: %s is the sandbox itself, not a file in it", src, path);
        } else {
            *place = PC_INSIDE;
            *relative = pc_strdup(absolute + strlen(root) + (strcmp(root, "/") == 0 ? 0 : 1));
        }
    } else {
        *place = PC_OUTSIDE;
    }
    free(absolute);
    return status;
}

int pc_mkdirs(const char *dir) {
    if (!*dir) {
        return pc_fail(PC_FAILED, "cannot make a directory with an empty name");
    }
    char *path = pc_strdup(dir);
    int status = 0;
    for (char *p = path + 1;; p++) {
        if (*p != '/' && *p != '\0') {
            continue;
        }
        char end = *p;
        *p = '\0';
        if (mkdir(path, 0755) == 0) {
            if (chmod(path, 0755) != 0) {
                status = pc_fail(PC_FAILED, "cannot make the directory %s: %s", path, strerror(errno));
                break;
            }
        } else {
            int error = errno;
            struct stat info;
            if (error != EEXIST || stat(path, &info) != 0 || !S_ISDIR(info.st_mode)) {
                status = pc_fail(PC_FAILED, "cannot make the directory %s: %s", path,
                                 strerror(error == EEXIST ? ENOTDIR : error));
                break;
            }
        }
        *p = end;
        if (end == '\0') {
            break;
        }
    }
    free(path);
    return status;
}

int pc_read_file(const char *path, char **text, size_t *len) {
    int fd = open(path, O_RDONLY);
    if (fd < 0) {
        return pc_fail(PC_FAILED, "cannot read %s: %s", path, strerror(errno));
    }
    size_t cap = 4096;
    size_t n = 0;
    char *buffer = pc_alloc(cap + 1);
    for (;;) {
        if (n == cap) {
            cap *= 2;
            buffer = pc_realloc(buffer, cap + 1);
        }
        ssize_t got = read(fd, buffer + n, cap - n);
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got < 0) {
            int error = errno;
            close(fd);
            free(buffer);
            return pc_fail(PC_FAILED, "cannot read %s: %s", path, strerror(error));
        }
        if (got == 0) {
            break;
        }
        n += (size_t)got;
    }
    if (close(fd) != 0) {
        free(buffer);
        return pc_fail(PC_FAILED, "cannot read %s: %s", path, strerror(errno));
    }
    buffer[n] = '\0';
    *text = buffer;
    *len = n;
    return 0;
}

static int write_all(int fd, const char *data, size_t len) {
    while (len > 0) {
        ssize_t put = write(fd, data, len);
        if (put < 0 && errno == EINTR) {
            continue;
        }
        if (put < 0) {
            return -1;
        }
        data += put;
        len -= (size_t)put;
    }
    return 0;
}

int pc_write_file(const char *path, const char *data, size_t len) {
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) {
        return pc_fail(PC_FAILED, "cannot write %s: %s", path, strerror(errno));
    }
    if (fchmod(fd, 0644) != 0 || write_all(fd, data, len) != 0) {
        int error = errno;
        close(fd);
        return pc_fail(PC_FAILED, "cannot write %s: %s", path, strerror(error));
    }
    if (close(fd) != 0) {
        return pc_fail(PC_FAILED, "cannot write %s: %s", path, strerror(errno));
    }
    return 0;
}

/* Copies the file or directory at the sandbox path from to the same path
 * under mirror, following symlinks. */
static int copy_into(const char *mirror, const char *from) {
    struct stat info;
    if (stat(from, &info) != 0) {
        return pc_fail(PC_FAILED, "cannot copy %s: %s", from, strerror(errno));
    }
    char *to = pc_format("%s/%s", mirror, from);
    int status = 0;
    if (S_ISREG(info.st_mode)) {
        char *parent = pc_directory_of(to);
        char *data = NULL;
        size_t len = 0;
        status = pc_mkdirs(parent);
        if (!status) {
            status = pc_read_file(from, &data, &len);
        }
        if (!status) {
            status = pc_write_file(to, data, len);
        }
        free(data);
        free(parent);
    } else if (S_ISDIR(info.st_mode)) {
        DIR *dir = opendir(from);
        if (!dir) {
            status = pc_fail(PC_FAILED, "cannot copy %s: %s", from, strerror(errno));
        }
        while (dir && !status) {
            errno = 0;
            struct dirent *entry = readdir(dir);
            if (!entry) {
                if (errno != 0) {
                    status = pc_fail(PC_FAILED, "cannot copy %s: %s", from, strerror(errno));
                }
                break;
            }
            if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0) {
                char *child = pc_format("%s/%s", from, entry->d_name);
                status = copy_into(mirror, child);
                free(child);
            }
        }
        if (dir && closedir(dir) != 0 && !status) {
            status = pc_fail(PC_FAILED, "cannot copy %s: %s", from, strerror(errno));
        }
    } else {
        status = pc_fail(PC_FAILED, "cannot copy %s: not a file or a directory", from);
    }
    free(to);
    return status;
}

/* Adds a path the compile may read to copies when it is in the sandbox. One
 * that must be (the source, a --hdr) fails when it is not. */
static int add_copy(const char *src, const char *path, const char *root, const struct pc_toolchain *toolchain,
                    int required, struct pc_list *copies) {
    enum pc_place place;
    char *relative;
    int status = pc_classify(src, path, root, toolchain->toolkit, toolchain->host_root, &place, &relative);
    if (status) {
        return status;
    }
    if (place == PC_INSIDE) {
        pc_list_take(copies, relative);
    } else if (required && place == PC_HOST) {
        status = pc_fail(PC_FAILED, "%s: %s is in the host compiler's directory", src, path);
    } else if (required) {
        status = pc_fail(PC_FAILED, "%s: %s is outside the sandbox", src, path);
    }
    return status;
}

/* Parses scan's flags; every flag but --rdc, --dlto and --torch takes a value. */
static int parse_flags(int argc, char **argv, struct pc_toolchain_flags *toolchain, const char **src,
                       const char **out, struct pc_flags *flags, struct pc_list *hdrs) {
    for (int i = 0; i < argc; i++) {
        const char *flag = argv[i];
        if (strcmp(flag, "--rdc") == 0) {
            flags->rdc = 1;
            continue;
        }
        if (strcmp(flag, "--dlto") == 0) {
            flags->dlto = 1;
            continue;
        }
        if (strcmp(flag, "--torch") == 0) {
            flags->torch = 1;
            continue;
        }
        if (i + 1 >= argc) {
            return pc_fail(PC_USAGE, "scan: %s needs a value", flag);
        }
        const char *value = argv[++i];
        if (pc_toolchain_flag(flag, value, toolchain)) {
            continue;
        }
        if (strcmp(flag, "--src") == 0) {
            *src = value;
        } else if (strcmp(flag, "--out") == 0) {
            *out = value;
        } else if (strcmp(flag, "--arch") == 0) {
            pc_list_add(&flags->archs, value);
        } else if (strcmp(flag, "--include") == 0) {
            pc_list_add(&flags->includes, value);
        } else if (strcmp(flag, "--isystem") == 0) {
            pc_list_add(&flags->isystems, value);
        } else if (strcmp(flag, "--define") == 0) {
            pc_list_add(&flags->defines, value);
        } else if (strcmp(flag, "--cuda-flag") == 0) {
            pc_list_add(&flags->cuda_flags, value);
        } else if (strcmp(flag, "--cxx-flag") == 0) {
            pc_list_add(&flags->cxx_flags, value);
        } else if (strcmp(flag, "--hdr") == 0) {
            pc_list_add(hdrs, value);
        } else if (strcmp(flag, "--default-cuda-flags") == 0) {
            flags->default_cuda_flags = value;
        } else if (strcmp(flag, "--default-cxx-flags") == 0) {
            flags->default_cxx_flags = value;
        } else {
            return pc_fail(PC_USAGE, "scan: unknown flag %s", flag);
        }
    }
    if (!pc_toolchain_complete(toolchain) || !*src || !*out || !flags->default_cuda_flags ||
        !flags->default_cxx_flags) {
        return pc_fail(PC_USAGE, "scan needs --toolkit, --device-compiler, --host-compiler, --host-root, --src, "
                                 "--out, --default-cuda-flags and --default-cxx-flags");
    }
    return 0;
}

/* An include directory is written into the compile's arguments, so it must
 * be relative: an absolute one would name a directory outside the mirror. */
static int check_relative(const char *src, const struct pc_list *dirs) {
    for (size_t i = 0; i < dirs->len; i++) {
        if (dirs->items[i][0] == '/') {
            return pc_fail(PC_USAGE, "%s: include directory %s is absolute; give it relative to the sandbox",
                           src, dirs->items[i]);
        }
    }
    return 0;
}

static int write_argv(const char *src, const char *mirror, const struct pc_list *args) {
    size_t len = 0;
    for (size_t i = 0; i < args->len; i++) {
        if (strchr(args->items[i], '\n')) {
            return pc_fail(PC_USAGE, "%s: the argument \"%s\" holds a line break", src, args->items[i]);
        }
        len += strlen(args->items[i]) + 1;
    }
    char *text = pc_alloc(len + 1);
    size_t n = 0;
    for (size_t i = 0; i < args->len; i++) {
        size_t arg_len = strlen(args->items[i]);
        memcpy(text + n, args->items[i], arg_len);
        n += arg_len;
        text[n++] = '\n';
    }
    char *dir = pc_format("%s/" MIRROR_META, mirror);
    char *path = pc_format("%s/argv", dir);
    int status = pc_mkdirs(dir);
    if (!status) {
        status = pc_write_file(path, text, n);
    }
    free(path);
    free(dir);
    free(text);
    return status;
}

/* Makes an empty file for the depfile, in TMPDIR (or /tmp), never in the
 * mirror. */
static int make_depfile(char **depfile) {
    const char *tmp = getenv("TMPDIR");
    if (!tmp || !*tmp) {
        tmp = "/tmp";
    }
    char *path = pc_format("%s/please_cuda.XXXXXX", tmp);
    int fd = mkstemp(path);
    if (fd < 0) {
        int error = errno;
        free(path);
        return pc_fail(PC_FAILED, "cannot make a depfile in %s: %s", tmp, strerror(error));
    }
    if (close(fd) != 0) {
        int error = errno;
        free(path);
        return pc_fail(PC_FAILED, "cannot make a depfile in %s: %s", tmp, strerror(error));
    }
    *depfile = path;
    return 0;
}

/* Runs the preprocessor over src with args and then pass, the arguments of one
 * pass, and appends every path its depfile names to depends. */
static int preprocess(const char *src, enum pc_language language, const struct pc_toolchain *toolchain,
                      const struct pc_list *args, const struct pc_list *pass, const char *depfile,
                      struct pc_list *depends) {
    struct pc_list command = {0};
    pc_list_take(&command, pc_compiler(language, toolchain));
    for (size_t i = 0; i < args->len; i++) {
        pc_list_take(&command, pc_substitute(args->items[i], toolchain));
    }
    for (size_t i = 0; i < pass->len; i++) {
        pc_list_add(&command, pass->items[i]);
    }
    const char *mode[] = {"-M", "-MF", depfile, "-MT", "obj", src};
    for (size_t i = 0; i < sizeof mode / sizeof *mode; i++) {
        pc_list_add(&command, mode[i]);
    }
    char *text = NULL;
    size_t text_len = 0;
    int exit_status = 0;
    int status = pc_run(command.items, toolchain->env.items, NULL, &exit_status);
    if (!status && exit_status != 0) {
        status = pc_fail(exit_status, "%s: the preprocessor exited with status %d", src, exit_status);
    }
    if (!status) {
        status = pc_read_file(depfile, &text, &text_len);
    }
    if (!status) {
        status = pc_depfile_parse(src, text, text_len, depends);
    }
    free(text);
    pc_list_free(&command);
    return status;
}

/* Appends every file src includes, in any pass of its compile, to depends.
 * nvcc's depfile names the headers of all its passes. clang's names only those
 * of the last it runs, so it runs once for the host and once for each GPU
 * generation: a header may be included for one of them alone. */
static int find_includes(const char *src, enum pc_language language, const struct pc_toolchain *toolchain,
                         const struct pc_list *archs, const struct pc_list *args, const char *depfile,
                         struct pc_list *depends) {
    struct pc_list pass = {0};
    if (language != PC_CUDA || toolchain->device_compiler != PC_DEVICE_CLANG) {
        return preprocess(src, language, toolchain, args, &pass, depfile, depends);
    }
    pc_list_add(&pass, "--offload-host-only");
    int status = preprocess(src, language, toolchain, args, &pass, depfile, depends);
    pc_list_free(&pass);
    for (size_t i = 0; !status && i < archs->len; i++) {
        pc_list_add(&pass, "--offload-device-only");
        pc_list_add(&pass, "--no-offload-arch=all");
        pc_list_take(&pass, pc_format("--offload-arch=%s", archs->items[i]));
        status = preprocess(src, language, toolchain, args, &pass, depfile, depends);
        pc_list_free(&pass);
    }
    return status;
}

/* Copies every path of copies into the mirror, each once. */
static int copy_all(const char *src, const char *mirror, struct pc_list *copies) {
    pc_list_sort(copies);
    size_t meta_len = strlen(MIRROR_META);
    for (size_t i = 0; i < copies->len; i++) {
        const char *path = copies->items[i];
        if (i > 0 && strcmp(path, copies->items[i - 1]) == 0) {
            continue;
        }
        if (strncmp(path, MIRROR_META, meta_len) == 0 && (path[meta_len] == '/' || path[meta_len] == '\0')) {
            return pc_fail(PC_FAILED, "%s: %s collides with the mirror's own " MIRROR_META " directory", src,
                           path);
        }
        int status = copy_into(mirror, path);
        if (status) {
            return status;
        }
    }
    return 0;
}

static void free_flags(struct pc_flags *flags) {
    pc_list_free(&flags->archs);
    pc_list_free(&flags->includes);
    pc_list_free(&flags->isystems);
    pc_list_free(&flags->defines);
    pc_list_free(&flags->cuda_flags);
    pc_list_free(&flags->cxx_flags);
}

int pc_scan(int argc, char **argv) {
    struct pc_toolchain_flags toolchain_flags = {0};
    struct pc_toolchain toolchain = {0};
    const char *src = NULL;
    const char *out = NULL;
    struct pc_flags flags = {0};
    struct pc_list hdrs = {0};
    struct pc_list args = {0};
    struct pc_list depends = {0};
    struct pc_list copies = {0};
    char *root = NULL;
    char *depfile = NULL;
    enum pc_language language = PC_CUDA;

    int status = parse_flags(argc, argv, &toolchain_flags, &src, &out, &flags, &hdrs);
    if (!status) {
        status = pc_language_of(src, &language);
    }
    if (!status) {
        status = check_relative(src, &flags.includes);
    }
    if (!status) {
        status = check_relative(src, &flags.isystems);
    }
    if (!status) {
        status = pc_toolchain_open(src, &toolchain_flags, &toolchain);
    }
    if (!status) {
        status = pc_compiler_args(src, language, &flags, &toolchain, &args);
    }
    if (!status) {
        root = realpath(".", NULL);
        if (!root) {
            status = pc_fail(PC_FAILED, "cannot read the working directory: %s", strerror(errno));
        }
    }
    if (!status) {
        status = make_depfile(&depfile);
    }
    if (!status) {
        status = find_includes(src, language, &toolchain, &flags.archs, &args, depfile, &depends);
    }
    if (!status) {
        status = add_copy(src, src, root, &toolchain, 1, &copies);
    }
    for (size_t i = 0; !status && i < depends.len; i++) {
        status = add_copy(src, depends.items[i], root, &toolchain, 0, &copies);
    }
    if (!status) {
        status = pc_find_identical(&depends, &toolchain, &copies);
    }
    for (size_t i = 0; !status && i < hdrs.len; i++) {
        status = add_copy(src, hdrs.items[i], root, &toolchain, 1, &copies);
    }
    if (!status) {
        status = pc_mkdirs(out);
    }
    if (!status) {
        status = copy_all(src, out, &copies);
    }
    if (!status) {
        status = write_argv(src, out, &args);
    }

    if (depfile && unlink(depfile) != 0 && !status) {
        status = pc_fail(PC_FAILED, "cannot remove the depfile %s: %s", depfile, strerror(errno));
    }
    free(depfile);
    free(root);
    pc_list_free(&copies);
    pc_list_free(&depends);
    pc_list_free(&args);
    pc_list_free(&hdrs);
    free_flags(&flags);
    pc_toolchain_free(&toolchain);
    return status;
}
