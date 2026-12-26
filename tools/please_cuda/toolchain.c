/*
 * The compilers, their commands, their environment and running them, with the
 * failure, memory and string-list helpers every subcommand shares.
 */
#include "please_cuda.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define BLANKS " \t"
#define DIGITS "0123456789"

extern char **environ;

char pc_error[1024];

int pc_fail(int status, const char *format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(pc_error, sizeof pc_error, format, args);
    va_end(args);
    fprintf(stderr, "please_cuda: %s\n", pc_error);
    return status;
}

static void out_of_memory(void) {
    fputs("please_cuda: out of memory\n", stderr);
    exit(PC_FAILED);
}

void *pc_alloc(size_t size) {
    void *pointer = malloc(size ? size : 1);
    if (!pointer) {
        out_of_memory();
    }
    return pointer;
}

void *pc_realloc(void *pointer, size_t size) {
    void *resized = realloc(pointer, size ? size : 1);
    if (!resized) {
        out_of_memory();
    }
    return resized;
}

char *pc_strdup(const char *s) {
    size_t len = strlen(s);
    char *copy = pc_alloc(len + 1);
    memcpy(copy, s, len + 1);
    return copy;
}

char *pc_format(const char *format, ...) {
    va_list args;
    va_start(args, format);
    int len = vsnprintf(NULL, 0, format, args);
    va_end(args);
    if (len < 0) {
        out_of_memory();
    }
    char *s = pc_alloc((size_t)len + 1);
    va_start(args, format);
    vsnprintf(s, (size_t)len + 1, format, args);
    va_end(args);
    return s;
}

void pc_list_take(struct pc_list *list, char *item) {
    if (list->len + 2 > list->cap) {
        list->cap = list->cap ? list->cap * 2 : 8;
        list->items = pc_realloc(list->items, list->cap * sizeof *list->items);
    }
    list->items[list->len++] = item;
    list->items[list->len] = NULL;
}

void pc_list_add(struct pc_list *list, const char *item) {
    pc_list_take(list, pc_strdup(item));
}

static int compare_strings(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

void pc_list_sort(struct pc_list *list) {
    if (list->len > 1) {
        qsort(list->items, list->len, sizeof *list->items, compare_strings);
    }
}

void pc_list_free(struct pc_list *list) {
    for (size_t i = 0; i < list->len; i++) {
        free(list->items[i]);
    }
    free(list->items);
    list->items = NULL;
    list->len = 0;
    list->cap = 0;
}

int pc_language_of(const char *src, enum pc_language *language) {
    size_t len = strlen(src);
    if (len > 3 && strcmp(src + len - 3, ".cu") == 0) {
        *language = PC_CUDA;
        return 0;
    }
    if (len > 4 && strcmp(src + len - 4, ".cpp") == 0) {
        *language = PC_CXX;
        return 0;
    }
    return pc_fail(PC_USAGE, "%s: not a .cu or .cpp source", src);
}

/* An arch matches ^(sm|compute)_[0-9]+[a-z]?$. */
int pc_valid_arch(const char *arch) {
    const char *p;
    if (strncmp(arch, "sm_", 3) == 0) {
        p = arch + 3;
    } else if (strncmp(arch, "compute_", 8) == 0) {
        p = arch + 8;
    } else {
        return 0;
    }
    if (*p < '0' || *p > '9') {
        return 0;
    }
    while (*p >= '0' && *p <= '9') {
        p++;
    }
    if (*p >= 'a' && *p <= 'z') {
        p++;
    }
    return *p == '\0';
}

/* Appends the words of a whitespace-separated string. */
static void add_words(struct pc_list *args, const char *words) {
    const char *p = words;
    while (*p) {
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') {
            p++;
        }
        const char *start = p;
        while (*p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') {
            p++;
        }
        if (p > start) {
            pc_list_take(args, pc_format("%.*s", (int)(p - start), start));
        }
    }
}

/* The defines torch's cpp_extension gives nvcc for every extension
 * (COMMON_NVCC_FLAGS, torch v2.13.0): torch defines these operators itself. */
static const char *const TORCH_CUDA_DEFINES[] = {
    "-D__CUDA_NO_HALF_OPERATORS__",
    "-D__CUDA_NO_HALF_CONVERSIONS__",
    "-D__CUDA_NO_BFLOAT16_CONVERSIONS__",
    "-D__CUDA_NO_HALF2_OPERATORS__",
};

static void add_torch_defines(struct pc_list *args) {
    for (size_t i = 0; i < sizeof TORCH_CUDA_DEFINES / sizeof *TORCH_CUDA_DEFINES; i++) {
        pc_list_add(args, TORCH_CUDA_DEFINES[i]);
    }
}

/* Fails unless the device compiler can compile a .cu source as flags ask. */
static int check_cuda_flags(const char *src, const struct pc_flags *flags, enum pc_device_compiler device_compiler) {
    if (flags->archs.len == 0) {
        return pc_fail(PC_USAGE, "%s: no GPU generations (set Archs or archs)", src);
    }
    for (size_t i = 0; i < flags->archs.len; i++) {
        const char *arch = flags->archs.items[i];
        if (!pc_valid_arch(arch)) {
            return pc_fail(PC_USAGE, "%s: bad arch \"%s\"", src, arch);
        }
        if (strncmp(arch, "sm_", 3) == 0) {
            continue;
        }
        if (device_compiler == PC_DEVICE_CLANG) {
            return pc_fail(PC_USAGE, "%s: clang compiles machine code per arch; \"%s\" is nvcc only", src, arch);
        }
        if (flags->dlto) {
            return pc_fail(PC_USAGE, "%s: dlto needs sm_NN archs; \"%s\" ships PTX only", src, arch);
        }
    }
    if (flags->dlto && !flags->rdc) {
        return pc_fail(PC_USAGE, "%s: dlto needs rdc", src);
    }
    return 0;
}

static void add_nvcc_args(const struct pc_flags *flags, enum pc_host_family host_family, struct pc_list *args) {
    pc_list_add(args, "--compiler-bindir");
    pc_list_add(args, PC_HOST_TOKEN);
    if (host_family == PC_HOST_CLANG) {
        pc_list_add(args, PC_ALLOW_CLANG_HOST);
    }
    add_words(args, flags->default_cuda_flags);
    pc_list_add(args, "-Xcompiler");
    pc_list_add(args, "-fPIC");
    for (size_t i = 0; i < flags->archs.len; i++) {
        const char *arch = flags->archs.items[i];
        pc_list_add(args, "-gencode");
        if (flags->dlto) {
            /* nvcc refuses -dlto beside -gencode when it compiles; lto_NN
             * asks for the same intermediate code. */
            pc_list_take(args, pc_format("arch=compute_%s,code=lto_%s", arch + 3, arch + 3));
        } else if (strncmp(arch, "sm_", 3) == 0) {
            pc_list_take(args, pc_format("arch=compute_%s,code=%s", arch + 3, arch));
        } else {
            pc_list_take(args, pc_format("arch=%s,code=%s", arch, arch));
        }
    }
    if (flags->rdc) {
        pc_list_add(args, "-rdc=true");
    }
    if (flags->torch) {
        add_torch_defines(args);
        pc_list_add(args, "--expt-relaxed-constexpr");
    }
}

static void add_clang_args(const struct pc_flags *flags, int cccl, struct pc_list *args) {
    pc_list_add(args, "-x");
    pc_list_add(args, "cuda");
    pc_list_add(args, "--cuda-path=" PC_TOOLKIT_TOKEN);
    if (cccl) {
        /* nvcc's own nvcc.profile adds this directory, searched after the
         * toolkit's include. clang adds only include, as a system directory:
         * -isystem would come before it, and -idirafter comes after. */
        pc_list_add(args, "-idirafter");
        pc_list_add(args, PC_TOOLKIT_TOKEN "/include/cccl");
    }
    add_words(args, flags->default_cuda_flags);
    pc_list_add(args, "-fPIC");
    for (size_t i = 0; i < flags->archs.len; i++) {
        pc_list_take(args, pc_format("--offload-arch=%s", flags->archs.items[i]));
        pc_list_take(args, pc_format("--no-cuda-include-ptx=%s", flags->archs.items[i]));
    }
    /* clang warns that --no-cuda-include-ptx is unused when it only
     * preprocesses, and with rdc: under a target's -Werror, an error. */
    pc_list_add(args, "-Wno-unused-command-line-argument");
    if (flags->rdc) {
        pc_list_add(args, "-fgpu-rdc");
        pc_list_add(args, "--offload-new-driver");
    }
    if (flags->dlto) {
        pc_list_add(args, "-foffload-lto");
    }
    if (flags->torch) {
        add_torch_defines(args);
    }
}

int pc_compiler_args(const char *src, enum pc_language language, const struct pc_flags *flags,
                     const struct pc_toolchain *toolchain, struct pc_list *args) {
    if (language == PC_CUDA) {
        int status = check_cuda_flags(src, flags, toolchain->device_compiler);
        if (status) {
            return status;
        }
        if (toolchain->device_compiler == PC_DEVICE_CLANG) {
            add_clang_args(flags, toolchain->cccl, args);
        } else {
            add_nvcc_args(flags, toolchain->host_family, args);
        }
    } else {
        add_words(args, flags->default_cxx_flags);
        pc_list_add(args, "-fPIC");
        pc_list_add(args, "-isystem");
        pc_list_add(args, PC_TOOLKIT_TOKEN "/include");
    }
    for (size_t i = 0; i < flags->includes.len; i++) {
        pc_list_take(args, pc_format("-I%s", flags->includes.items[i]));
    }
    for (size_t i = 0; i < flags->isystems.len; i++) {
        pc_list_add(args, "-isystem");
        pc_list_add(args, flags->isystems.items[i]);
    }
    for (size_t i = 0; i < flags->defines.len; i++) {
        pc_list_take(args, pc_format("-D%s", flags->defines.items[i]));
    }
    const struct pc_list *own = language == PC_CUDA ? &flags->cuda_flags : &flags->cxx_flags;
    for (size_t i = 0; i < own->len; i++) {
        pc_list_add(args, own->items[i]);
    }
    return 0;
}

void pc_clang_link_flags(const char *toolkit, int dlto, const struct pc_list *archs, struct pc_list *args) {
    pc_list_add(args, "--offload-new-driver");
    pc_list_add(args, "-fgpu-rdc");
    if (dlto) {
        pc_list_add(args, "-foffload-lto");
    }
    pc_list_take(args, pc_format("--cuda-path=%s", toolkit));
    for (size_t i = 0; i < archs->len; i++) {
        pc_list_take(args, pc_format("--offload-arch=%s", archs->items[i]));
    }
}

char *pc_compiler(enum pc_language language, const struct pc_toolchain *toolchain) {
    if (language == PC_CUDA && toolchain->device_compiler == PC_DEVICE_NVCC) {
        return pc_format("%s/bin/nvcc", toolchain->toolkit);
    }
    return pc_strdup(toolchain->host_compiler);
}

/* arg with every token replaced by value. */
static char *replace(const char *arg, const char *token, const char *value) {
    size_t token_len = strlen(token);
    size_t value_len = strlen(value);
    size_t count = 0;
    for (const char *p = strstr(arg, token); p; p = strstr(p + token_len, token)) {
        count++;
    }
    char *out = pc_alloc(strlen(arg) + count * value_len + 1);
    char *o = out;
    const char *p = arg;
    for (const char *t = strstr(p, token); t; t = strstr(p, token)) {
        memcpy(o, p, (size_t)(t - p));
        o += t - p;
        memcpy(o, value, value_len);
        o += value_len;
        p = t + token_len;
    }
    strcpy(o, p);
    return out;
}

char *pc_substitute(const char *arg, const struct pc_toolchain *toolchain) {
    char *with_toolkit = replace(arg, PC_TOOLKIT_TOKEN, toolchain->toolkit);
    char *with_both = replace(with_toolkit, PC_HOST_TOKEN, toolchain->host_compiler);
    free(with_toolkit);
    return with_both;
}

void pc_environment(const char *toolkit, struct pc_list *env) {
    /* Every compiler is run by its path, and finds its own programs by it. */
    const char *path = getenv("PATH");
    pc_list_take(env, path ? pc_format("PATH=%s/bin:%s", toolkit, path) : pc_format("PATH=%s/bin", toolkit));
    const char *tmpdir = getenv("TMPDIR");
    if (tmpdir) {
        pc_list_take(env, pc_format("TMPDIR=%s", tmpdir));
    }
    /* nvcc writes its working directory into LTO code, and takes it from PWD
     * when PWD names it: this name does, in whichever directory it runs. */
    pc_list_add(env, "PWD=/proc/self/cwd");
}

/* Starts argv as pc_run runs it. Its stdout goes to output, or to this
 * process's when that is negative, and its stderr to the file errors, or to
 * this process's when that is NULL. */
static int start(char *const argv[], char *const env[], const char *cwd, int output, const char *errors,
                 pid_t *pid) {
    *pid = fork();
    if (*pid < 0) {
        return pc_fail(PC_FAILED, "cannot start %s: %s", argv[0], strerror(errno));
    }
    if (*pid == 0) {
        if (output >= 0 && dup2(output, STDOUT_FILENO) < 0) {
            fprintf(stderr, "please_cuda: cannot read the output of %s: %s\n", argv[0], strerror(errno));
            _exit(127);
        }
        if (cwd && chdir(cwd) != 0) {
            fprintf(stderr, "please_cuda: cannot enter %s: %s\n", cwd, strerror(errno));
            _exit(127);
        }
        if (errors) {
            int fd = open(errors, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd < 0 || dup2(fd, STDERR_FILENO) < 0) {
                fprintf(stderr, "please_cuda: cannot write %s: %s\n", errors, strerror(errno));
                _exit(127);
            }
            close(fd);
        }
        /* execvp looks the compiler up on the PATH of environ. */
        environ = (char **)env;
        if (strchr(argv[0], '/')) {
            execve(argv[0], argv, (char **)env);
        } else {
            execvp(argv[0], argv);
        }
        fprintf(stderr, "please_cuda: cannot run %s: %s\n", argv[0], strerror(errno));
        _exit(127);
    }
    return 0;
}

/* Waits for the process start began for name, as pc_run does. */
static int wait_for(const char *name, pid_t pid, int *status) {
    int wstatus;
    while (waitpid(pid, &wstatus, 0) < 0) {
        if (errno != EINTR) {
            return pc_fail(PC_FAILED, "waiting for %s: %s", name, strerror(errno));
        }
    }
    if (WIFSIGNALED(wstatus)) {
        *status = 128 + WTERMSIG(wstatus);
        return 0;
    }
    if (!WIFEXITED(wstatus)) {
        return pc_fail(PC_FAILED, "%s stopped without exiting", name);
    }
    *status = WEXITSTATUS(wstatus);
    return 0;
}

int pc_run(char *const argv[], char *const env[], const char *cwd, int *status) {
    return pc_run_stderr(argv, env, cwd, NULL, status);
}

int pc_run_stderr(char *const argv[], char *const env[], const char *cwd, const char *errors, int *status) {
    pid_t pid;
    int started = start(argv, env, cwd, -1, errors, &pid);
    return started ? started : wait_for(argv[0], pid, status);
}

/* Reads fd to its end into *text, NUL-terminated. */
static int read_all(int fd, const char *name, char **text) {
    size_t cap = 16384;
    size_t len = 0;
    char *buffer = pc_alloc(cap + 1);
    for (;;) {
        if (len == cap) {
            cap *= 2;
            buffer = pc_realloc(buffer, cap + 1);
        }
        ssize_t got = read(fd, buffer + len, cap - len);
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got < 0) {
            int error = errno;
            free(buffer);
            return pc_fail(PC_FAILED, "cannot read the output of %s: %s", name, strerror(error));
        }
        if (got == 0) {
            break;
        }
        len += (size_t)got;
    }
    buffer[len] = '\0';
    *text = buffer;
    return 0;
}

/* Runs argv as pc_run does, in this directory, and reads its stdout into
 * *output, NUL-terminated. */
static int run_for_output(char *const argv[], char *const env[], char **output, int *status) {
    int ends[2];
    if (pipe(ends) != 0) {
        return pc_fail(PC_FAILED, "cannot read the output of %s: %s", argv[0], strerror(errno));
    }
    /* The child keeps only its stdout, so the reader sees the end when the
     * child exits. */
    if (fcntl(ends[0], F_SETFD, FD_CLOEXEC) != 0 || fcntl(ends[1], F_SETFD, FD_CLOEXEC) != 0) {
        int error = errno;
        close(ends[0]);
        close(ends[1]);
        return pc_fail(PC_FAILED, "cannot read the output of %s: %s", argv[0], strerror(error));
    }
    pid_t pid;
    int started = start(argv, env, NULL, ends[1], NULL, &pid);
    close(ends[1]);
    if (started) {
        close(ends[0]);
        return started;
    }
    int read_status = read_all(ends[0], argv[0], output);
    close(ends[0]);
    int waited = wait_for(argv[0], pid, status);
    return read_status ? read_status : waited;
}

char *pc_defined_digits(const char *text, const char *name) {
    size_t name_len = strlen(name);
    const char *line = text;
    while (line) {
        const char *p = line + strspn(line, BLANKS);
        line = strchr(line, '\n');
        if (line) {
            line++;
        }
        if (*p != '#') {
            continue;
        }
        p++;
        p += strspn(p, BLANKS);
        if (strncmp(p, "define", 6) != 0) {
            continue;
        }
        p += 6;
        p += strspn(p, BLANKS);
        if (strncmp(p, name, name_len) != 0 || strspn(p + name_len, BLANKS) == 0) {
            continue;
        }
        p += name_len;
        p += strspn(p, BLANKS);
        size_t digits = strspn(p, DIGITS);
        if (digits > 0) {
            return pc_format("%.*s", (int)digits, p);
        }
    }
    return NULL;
}

int pc_toolchain_flag(const char *flag, const char *value, struct pc_toolchain_flags *flags) {
    if (strcmp(flag, "--toolkit") == 0) {
        flags->toolkit = value;
    } else if (strcmp(flag, "--device-compiler") == 0) {
        flags->device_compiler = value;
    } else if (strcmp(flag, "--host-compiler") == 0) {
        flags->host_compiler = value;
    } else if (strcmp(flag, "--host-root") == 0) {
        flags->host_root = value;
    } else {
        return 0;
    }
    return 1;
}

int pc_toolchain_complete(const struct pc_toolchain_flags *flags) {
    return flags->toolkit && flags->device_compiler && flags->host_compiler && flags->host_root;
}

/* Whether the toolkit has the directory include/cccl. */
static int find_cccl(const char *what, const char *toolkit, int *cccl) {
    char *path = pc_format("%s/include/cccl", toolkit);
    struct stat info;
    int status = 0;
    if (stat(path, &info) == 0) {
        *cccl = S_ISDIR(info.st_mode);
    } else if (errno == ENOENT) {
        *cccl = 0;
    } else {
        status = pc_fail(PC_FAILED, "%s: cannot read %s: %s", what, path, strerror(errno));
    }
    free(path);
    return status;
}

/* Learns the host compiler's family from the macros it predefines, and for a
 * gcc its major version. */
static int find_host_family(const char *what, struct pc_toolchain *toolchain, char **gcc_major) {
    struct pc_list command = {0};
    const char *words[] = {toolchain->host_compiler, "-dM", "-E", "-x", "c", "/dev/null"};
    for (size_t i = 0; i < sizeof words / sizeof *words; i++) {
        pc_list_add(&command, words[i]);
    }
    char *macros = NULL;
    int exit_status = 0;
    int status = run_for_output(command.items, toolchain->env.items, &macros, &exit_status);
    if (!status && exit_status != 0) {
        status = pc_fail(exit_status, "%s: %s exited with status %d when asked for its macros", what,
                         toolchain->host_compiler, exit_status);
    }
    if (!status) {
        /* clang defines __GNUC__ too. */
        char *clang = pc_defined_digits(macros, "__clang__");
        *gcc_major = clang ? NULL : pc_defined_digits(macros, "__GNUC__");
        toolchain->host_family = clang ? PC_HOST_CLANG : PC_HOST_GCC;
        if (!clang && !*gcc_major) {
            status = pc_fail(PC_USAGE, "%s is neither gcc nor clang", toolchain->host_compiler);
        }
        free(clang);
    }
    free(macros);
    pc_list_free(&command);
    return status;
}

int pc_toolchain_open(const char *what, const struct pc_toolchain_flags *flags, struct pc_toolchain *toolchain) {
    if (strcmp(flags->device_compiler, PC_DEVICE_NVCC_NAME) == 0) {
        toolchain->device_compiler = PC_DEVICE_NVCC;
    } else if (strcmp(flags->device_compiler, PC_DEVICE_CLANG_NAME) == 0) {
        toolchain->device_compiler = PC_DEVICE_CLANG;
    } else {
        return pc_fail(PC_USAGE, "%s: DeviceCompiler is nvcc or clang, not \"%s\"", what, flags->device_compiler);
    }
    toolchain->toolkit = realpath(flags->toolkit, NULL);
    if (!toolchain->toolkit) {
        return pc_fail(PC_FAILED, "%s: the toolkit %s: %s", what, flags->toolkit, strerror(errno));
    }
    int status = find_cccl(what, toolchain->toolkit, &toolchain->cccl);
    if (status) {
        return status;
    }
    toolchain->host_root = realpath(flags->host_root, NULL);
    if (!toolchain->host_root) {
        return pc_fail(PC_FAILED, "%s: the host compiler's directory %s: %s", what, flags->host_root, strerror(errno));
    }
    if (access(flags->host_compiler, X_OK) != 0) {
        return pc_fail(PC_FAILED, "%s: the host compiler %s: %s", what, flags->host_compiler, strerror(errno));
    }
    status = pc_absolute(flags->host_compiler, &toolchain->host_compiler);
    if (status) {
        return status;
    }
    pc_environment(toolchain->toolkit, &toolchain->env);
    char *gcc_major = NULL;
    status = find_host_family(what, toolchain, &gcc_major);
    if (!status && toolchain->device_compiler == PC_DEVICE_CLANG && toolchain->host_family == PC_HOST_GCC) {
        status = pc_fail(PC_USAGE, "%s: DeviceCompiler clang needs a clang HostCompiler; %s is gcc %s", what,
                         toolchain->host_compiler, gcc_major);
    }
    free(gcc_major);
    return status;
}

void pc_toolchain_free(struct pc_toolchain *toolchain) {
    free(toolchain->toolkit);
    free(toolchain->host_compiler);
    free(toolchain->host_root);
    pc_list_free(&toolchain->env);
}
