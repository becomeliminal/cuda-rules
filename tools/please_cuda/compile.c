/*
 * please_cuda compile: compiles one source inside the mirror its scan wrote,
 * with the arguments the scan recorded, then makes the object the same bytes
 * on every build.
 */
#include "please_cuda.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define FNV_OFFSET_BASIS 2166136261u
#define FNV_PRIME 16777619u

/* FNV-1a over len bytes, continuing from hash. */
static uint32_t fnv1a(uint32_t hash, const char *bytes, size_t len) {
    for (size_t i = 0; i < len; i++) {
        hash ^= (unsigned char)bytes[i];
        hash *= FNV_PRIME;
    }
    return hash;
}

uint32_t pc_random_seed(const char *src, const char *args, size_t args_len) {
    /* The source's terminating NUL separates it from the arguments. */
    return fnv1a(fnv1a(FNV_OFFSET_BASIS, src, strlen(src) + 1), args, args_len);
}

int pc_compilation_flag(const char *flag, const char *value, struct pc_compilation_flags *flags) {
    if (strcmp(flag, "--mirror") == 0) {
        flags->mirror = value;
    } else if (strcmp(flag, "--src") == 0) {
        flags->src = value;
    } else {
        return pc_toolchain_flag(flag, value, &flags->toolchain);
    }
    return 1;
}

int pc_compilation_complete(const struct pc_compilation_flags *flags) {
    return pc_toolchain_complete(&flags->toolchain) && flags->mirror && flags->src;
}

/* Parses compile's flags; every flag takes a value. */
static int parse_flags(int argc, char **argv, struct pc_compilation_flags *compilation, const char **out,
                       const char **time) {
    for (int i = 0; i < argc; i += 2) {
        const char *flag = argv[i];
        if (i + 1 >= argc) {
            return pc_fail(PC_USAGE, "compile: %s needs a value", flag);
        }
        const char *value = argv[i + 1];
        if (pc_compilation_flag(flag, value, compilation)) {
            continue;
        }
        if (strcmp(flag, "--out") == 0) {
            *out = value;
        } else if (strcmp(flag, "--time") == 0) {
            *time = value;
        } else {
            return pc_fail(PC_USAGE, "compile: unknown flag %s", flag);
        }
    }
    if (!pc_compilation_complete(compilation) || !*out) {
        return pc_fail(PC_USAGE, "compile needs " PC_COMPILATION_FLAGS " and --out");
    }
    return 0;
}

/* The source is compiled at its path inside the mirror. nvcc and clang name
 * the machine code's file after a .cu source, and give it to the toolkit's
 * fatbinary in a list it splits at commas. */
static int check_source(const char *src, enum pc_language language) {
    char *normal = pc_normalise(src);
    int outside = src[0] == '/' || strcmp(normal, "..") == 0 || strncmp(normal, "../", 3) == 0;
    free(normal);
    if (outside) {
        return pc_fail(PC_USAGE, "%s: the source must be a path inside the sandbox", src);
    }
    const char *slash = strrchr(src, '/');
    if (language == PC_CUDA && strchr(slash ? slash : src, ',')) {
        return pc_fail(PC_USAGE, "%s: a .cu source whose name holds a comma cannot be compiled", src);
    }
    return 0;
}

/* Reads the arguments the scan recorded, one per line, the tokens replaced,
 * and the seed pc_random_seed gives the source and the arguments as
 * recorded. */
static int read_args(const char *src, const char *mirror, const struct pc_toolchain *toolchain, struct pc_list *args,
                     uint32_t *seed) {
    char *path = pc_format("%s/.please_cuda/argv", mirror);
    char *text = NULL;
    size_t len = 0;
    int status = pc_read_file(path, &text, &len);
    if (!status && len > 0 && text[len - 1] != '\n') {
        status = pc_fail(PC_FAILED, "%s: %s does not end with a line break", src, path);
    }
    if (!status && memchr(text, '\0', len)) {
        status = pc_fail(PC_FAILED, "%s: %s holds a NUL byte", src, path);
    }
    if (!status) {
        *seed = pc_random_seed(src, text, len);
    }
    for (char *line = text; !status && line < text + len;) {
        char *end = strchr(line, '\n');
        *end = '\0';
        pc_list_take(args, pc_substitute(line, toolchain));
        line = end + 1;
    }
    free(text);
    free(path);
    return status;
}

int pc_prepare_output(const char *path, char **absolute) {
    int status = pc_absolute(path, absolute);
    if (status) {
        return status;
    }
    char *dir = pc_directory_of(*absolute);
    status = pc_mkdirs(dir);
    free(dir);
    if (!status && unlink(*absolute) != 0 && errno != ENOENT) {
        status = pc_fail(PC_FAILED, "cannot replace %s: %s", *absolute, strerror(errno));
    }
    return status;
}

/* The characters percent_encoded keeps. */
#define PLAIN "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_./+-"

/* s with every byte that is not one of PLAIN written %XX, its value in hex, so
 * two strings that differ still do. */
static char *percent_encoded(const char *s) {
    char *encoded = pc_alloc(strlen(s) * 3 + 1);
    char *e = encoded;
    for (const char *p = s; *p; p++) {
        if (strchr(PLAIN, *p)) {
            *e++ = *p;
        } else {
            const char hex[] = "0123456789abcdef";
            unsigned char byte = (unsigned char)*p;
            *e++ = '%';
            *e++ = hex[byte / 16];
            *e++ = hex[byte % 16];
        }
    }
    *e = '\0';
    return encoded;
}

/* Appends what makes a .cu object's names the same on every build. */
static void add_identity(const char *src, uint32_t seed, enum pc_device_compiler device_compiler,
                         struct pc_list *command) {
    if (device_compiler == PC_DEVICE_CLANG) {
        /* clang names what a file keeps to itself (static and anonymous
         * device code) from the source's absolute path. The seed takes its
         * place. */
        pc_list_take(command, pc_format("-cuid=%08x", (unsigned int)seed));
        return;
    }
    /* cudafe++ names the module, and each anonymous namespace, from the
     * source's absolute path and, when the source defines no external symbol,
     * from its mtime and its own process id. The seed and the path inside the
     * sandbox take their place. nvcc splits the path at a space or a comma,
     * and cudafe++ only hashes it, so it is encoded. */
    char *name = percent_encoded(src);
    pc_list_take(command, pc_format("-frandom-seed=0x%08x", (unsigned int)seed));
    pc_list_add(command, "-Xcudafe");
    pc_list_take(command, pc_format("--orig_src_path_name=%s", name));
    free(name);
}

/* The first line of the table nvcc --time writes. clang has no table of its
 * steps, so with it this line is all there is. */
#define TIME_HEADER                                                                                          \
    "source file name , phase name , phase input files , phase output file , arch , tool, metric , unit\n"

int pc_compilation_open(const struct pc_compilation_flags *flags, struct pc_compilation *compilation) {
    const char *src = flags->src;
    struct pc_toolchain *toolchain = &compilation->toolchain;
    struct pc_list args = {0};
    uint32_t seed = 0;
    compilation->src = src;
    compilation->mirror = flags->mirror;
    int status = pc_language_of(src, &compilation->language);
    if (!status) {
        status = check_source(src, compilation->language);
    }
    if (!status) {
        status = pc_toolchain_open(src, &flags->toolchain, toolchain);
    }
    if (!status) {
        status = read_args(src, flags->mirror, toolchain, &args, &seed);
    }
    if (!status) {
        struct pc_list *command = &compilation->command;
        pc_list_take(command, pc_compiler(compilation->language, toolchain));
        for (size_t i = 0; i < args.len; i++) {
            pc_list_add(command, args.items[i]);
        }
        if (compilation->language == PC_CUDA) {
            add_identity(src, seed, toolchain->device_compiler, command);
        }
    }
    pc_list_free(&args);
    return status;
}

void pc_compilation_free(struct pc_compilation *compilation) {
    pc_toolchain_free(&compilation->toolchain);
    pc_list_free(&compilation->command);
}

int pc_compile(int argc, char **argv) {
    struct pc_compilation_flags flags = {0};
    struct pc_compilation compilation = {0};
    const char *out = NULL;
    const char *time = NULL;
    char *out_path = NULL;
    char *time_path = NULL;

    int status = parse_flags(argc, argv, &flags, &out, &time);
    if (!status) {
        status = pc_compilation_open(&flags, &compilation);
    }
    if (!status && compilation.language == PC_CXX && time) {
        status = pc_fail(PC_USAGE, "%s: --time is for .cu sources only", compilation.src);
    }
    if (!status) {
        status = pc_prepare_output(out, &out_path);
    }
    if (!status && time) {
        /* nvcc appends its table to the file, so it starts from none. */
        status = pc_prepare_output(time, &time_path);
    }
    int by_nvcc = compilation.language == PC_CUDA && compilation.toolchain.device_compiler == PC_DEVICE_NVCC;
    if (!status) {
        struct pc_list *command = &compilation.command;
        if (time_path && by_nvcc) {
            pc_list_add(command, "--time");
            pc_list_add(command, time_path);
        }
        const char *tail[] = {"-c", compilation.src, "-o", out_path};
        for (size_t i = 0; i < sizeof tail / sizeof *tail; i++) {
            pc_list_add(command, tail[i]);
        }
        int exit_status = 0;
        status = pc_run(command->items, compilation.toolchain.env.items, compilation.mirror, &exit_status);
        if (!status && exit_status != 0) {
            status = pc_fail(exit_status, "%s: the compiler exited with status %d", compilation.src, exit_status);
        }
    }
    if (!status && by_nvcc) {
        status = pc_elf_normalise(out_path);
    }
    if (!status && time_path && !by_nvcc) {
        status = pc_write_file(time_path, TIME_HEADER, strlen(TIME_HEADER));
    }
    /* A failed compile leaves no output behind; the compile's failure is the
     * status returned, and one to remove an output is reported beside it. */
    const char *outputs[] = {out_path, time_path};
    for (size_t i = 0; status && i < sizeof outputs / sizeof *outputs; i++) {
        if (outputs[i] && unlink(outputs[i]) != 0 && errno != ENOENT) {
            pc_fail(PC_FAILED, "cannot remove %s: %s", outputs[i], strerror(errno));
        }
    }

    free(time_path);
    free(out_path);
    pc_compilation_free(&compilation);
    return status;
}
