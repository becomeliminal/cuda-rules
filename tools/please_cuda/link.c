/*
 * please_cuda link: links every object in the sandbox, and what they need of
 * the C++ libraries beside them, into one file: a CPython extension module,
 * named as the interpreter whose headers it is given names it, and checked to
 * define the function an import calls; or, with --executable, a program with
 * the CUDA runtime linked in, as nvcc links one.
 */
#include "please_cuda.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* What link's flags give. */
struct options {
    struct pc_toolchain_flags toolchain;
    const char *executable; /* the program to link; NULL to link a module */
    const char *module;
    const char *python_include;
    const char *out_dir;
    struct pc_list ld;
    struct pc_list alwayslink; /* C++ libraries to link whole, whatever refers to them */
    struct pc_list device_libs; /* directories, each the libraries given to one device link */
    struct pc_list runpaths;
    struct pc_list archs;
    int torch; /* the module is one over torch */
    int rdc;  /* some objects hold relocatable device code */
    int dlto; /* some of those hold LTO intermediate code */
};

/* Parses link's flags; every flag but --torch, --rdc and --dlto takes a value. */
static int parse_flags(int argc, char **argv, struct options *options) {
    for (int i = 0; i < argc; i++) {
        const char *flag = argv[i];
        if (strcmp(flag, "--torch") == 0) {
            options->torch = 1;
            continue;
        }
        if (strcmp(flag, "--rdc") == 0) {
            options->rdc = 1;
            continue;
        }
        if (strcmp(flag, "--dlto") == 0) {
            options->dlto = 1;
            continue;
        }
        if (i + 1 >= argc) {
            return pc_fail(PC_USAGE, "link: %s needs a value", flag);
        }
        const char *value = argv[++i];
        if (pc_toolchain_flag(flag, value, &options->toolchain)) {
            continue;
        }
        if (strcmp(flag, "--executable") == 0) {
            options->executable = value;
        } else if (strcmp(flag, "--module") == 0) {
            options->module = value;
        } else if (strcmp(flag, "--python-include") == 0) {
            if (options->python_include && strcmp(options->python_include, value) != 0) {
                return pc_fail(PC_USAGE, "link: two CPythons to link for, %s and %s", options->python_include, value);
            }
            options->python_include = value;
        } else if (strcmp(flag, "--out-dir") == 0) {
            options->out_dir = value;
        } else if (strcmp(flag, "--ld") == 0) {
            pc_list_add(&options->ld, value);
        } else if (strcmp(flag, "--alwayslink") == 0) {
            pc_list_add(&options->alwayslink, value);
        } else if (strcmp(flag, "--device-libs") == 0) {
            pc_list_add(&options->device_libs, value);
        } else if (strcmp(flag, "--runpath") == 0) {
            pc_list_add(&options->runpaths, value);
        } else if (strcmp(flag, "--arch") == 0) {
            pc_list_add(&options->archs, value);
        } else {
            return pc_fail(PC_USAGE, "link: unknown flag %s", flag);
        }
    }
    if (options->executable) {
        if (options->module || options->python_include || options->out_dir || options->runpaths.len > 0 ||
            options->torch) {
            return pc_fail(PC_USAGE, "link: --executable takes no --module, --python-include, --out-dir, --runpath or "
                                     "--torch");
        }
        if (!pc_toolchain_complete(&options->toolchain)) {
            return pc_fail(PC_USAGE, "link: --executable needs --toolkit, --device-compiler, --host-compiler and "
                                     "--host-root");
        }
        return 0;
    }
    if (!pc_toolchain_complete(&options->toolchain) || !options->module || !options->out_dir) {
        return pc_fail(PC_USAGE, "link needs --toolkit, --device-compiler, --host-compiler, --host-root, --module "
                                 "and --out-dir");
    }
    /* Each part of the module's name is part of a path, and the last of a C
     * function's name too. */
    for (const char *part = options->module; part;) {
        size_t len = strspn(part, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_");
        if (len == 0 || (part[len] && part[len] != '.')) {
            return pc_fail(PC_USAGE, "link: the module \"%s\" is not a C identifier, or several joined by dots",
                           options->module);
        }
        part = part[len] ? part + len + 1 : NULL;
    }
    if (!options->python_include) {
        return pc_fail(PC_FAILED, "%s: no --python-include; is a %s target among the deps?", options->module,
                       options->torch ? "torch_headers" : "python_headers");
    }
    return 0;
}

/* The -Wl, argument that hands ld a flag. As in cc-rules, whose cc:ld: labels
 * these are, a space separates two of ld's arguments. */
static char *linker_argument(const char *flag) {
    char *argument = pc_format("-Wl,%s", flag);
    for (char *p = strchr(argument, ' '); p; p = strchr(p, ' ')) {
        *p = ',';
    }
    return argument;
}

/* Fails unless the module's file defines PyInit_<name>, which import calls. The
 * name is the module's without its packages. */
static int check_init(const struct options *options, const char *path) {
    const char *dot = strrchr(options->module, '.');
    const char *name = dot ? dot + 1 : options->module;
    char *symbol = pc_format("PyInit_%s", name);
    int defined = 0;
    int status = pc_elf_defines(path, symbol, &defined);
    if (!status && !defined && options->torch) {
        status = pc_fail(PC_FAILED, "%s: no %s; does the binding use TORCH_EXTENSION_NAME?", options->module, symbol);
    } else if (!status && !defined) {
        status = pc_fail(PC_FAILED, "%s: no %s; does the binding name its module %s?", options->module, symbol, name);
    }
    free(symbol);
    return status;
}

/* Appends the linker, which is the host compiler, and the flags that come
 * before the objects. With clang as the device compiler it also device-links
 * the relocatable objects. */
static int add_linker(const struct options *options, const struct pc_toolchain *toolchain, const char *out,
                      struct pc_list *command) {
    int device_link = toolchain->device_compiler == PC_DEVICE_CLANG && (options->rdc || options->dlto);
    if (device_link) {
        /* nvlink writes clang's library directory into the image. clang finds
         * that directory from its own path, which is absolute unless it is
         * run by a relative one and told to keep it, as is the clang it runs
         * for the device code. */
        char *relative = NULL;
        int status = pc_relative(options->toolchain.host_compiler, &relative);
        if (status) {
            return status;
        }
        pc_list_take(command, pc_format("%s%s", strchr(relative, '/') ? "" : "./", relative));
        free(relative);
    } else {
        pc_list_add(command, toolchain->host_compiler);
    }
    if (!options->executable) {
        pc_list_add(command, "-shared");
    }
    pc_list_add(command, "-o");
    pc_list_add(command, out);
    if (device_link) {
        pc_clang_link_flags(toolchain->toolkit, options->dlto, &options->archs, command);
        const char *keep_relative[] = {"-no-canonical-prefixes", "-Xoffload-compiler", "-no-canonical-prefixes"};
        for (size_t i = 0; i < sizeof keep_relative / sizeof *keep_relative; i++) {
            pc_list_add(command, keep_relative[i]);
        }
    }
    return 0;
}

static int contains(const struct pc_list *list, const char *item) {
    for (size_t i = 0; i < list->len; i++) {
        if (strcmp(list->items[i], item) == 0) {
            return 1;
        }
    }
    return 0;
}

/* Whether path is a file below one of the directories dirs. */
static int is_below(const char *path, const struct pc_list *dirs) {
    for (size_t i = 0; i < dirs->len; i++) {
        size_t len = strlen(dirs->items[i]);
        if (strncmp(path, dirs->items[i], len) == 0 && path[len] == '/') {
            return 1;
        }
    }
    return 0;
}

/* Whether path is a copy of the static CUDA runtime, which a C++ program lists
 * as a dependency. A program's link here names its own, and a module over torch
 * shares torch's. */
static int is_runtime(const char *path) {
    const char *slash = strrchr(path, '/');
    return strcmp(slash ? slash + 1 : path, "libcudart_static.a") == 0;
}

/* Appends the device libraries, then the archives of the C++ libraries in the
 * sandbox, ordered by their paths. With a C++ library they are a group, which
 * ld searches until it finds nothing new, so each may refer to any other. ld
 * takes from an archive only what something refers to, unless --alwayslink
 * names it. */
static int add_libraries(const char *name, const struct options *options, const struct pc_toolchain *toolchain,
                         struct pc_list *command) {
    struct pc_list found = {0};
    struct pc_list whole = {0};
    struct pc_list archives = {0};
    int status = pc_find_files(".", ".a", toolchain, &found);
    pc_list_sort(&found);
    for (size_t i = 0; !status && i < options->alwayslink.len; i++) {
        /* cc-rules writes a library of the root package as /lib<name>.a. */
        char *relative = pc_format("./%s", options->alwayslink.items[i]);
        pc_list_take(&whole, pc_normalise(relative));
        free(relative);
        if (!contains(&found, whole.items[i])) {
            status = pc_fail(PC_FAILED, "%s: %s sets alwayslink, but is not among the files to link", name,
                             whole.items[i]);
        }
    }
    for (size_t i = 0; !status && i < found.len; i++) {
        const char *path = found.items[i];
        if ((is_runtime(path) && (options->executable || options->torch)) || is_below(path, &options->device_libs)) {
            continue;
        }
        if (contains(&whole, path)) {
            pc_list_add(&archives, "-Wl,--whole-archive");
            pc_list_add(&archives, path);
            pc_list_add(&archives, "-Wl,--no-whole-archive");
        } else {
            pc_list_add(&archives, path);
        }
    }
    if (archives.len > 0) {
        pc_list_add(command, "-Wl,--start-group");
    }
    if (!status) {
        /* clang's device link is this link, so it needs the device code of the
         * device libraries. nvcc's is over, and the object it left refers to
         * their host code, which registers that device code. */
        status = pc_find_device_libs(&options->device_libs, toolchain, command);
    }
    for (size_t i = 0; i < archives.len; i++) {
        pc_list_add(command, archives.items[i]);
    }
    if (archives.len > 0) {
        pc_list_add(command, "-Wl,--end-group");
    }
    pc_list_free(&archives);
    pc_list_free(&whole);
    pc_list_free(&found);
    return status;
}

int pc_link(int argc, char **argv) {
    struct options options = {0};
    struct pc_toolchain toolchain = {0};
    struct pc_list objects = {0};
    struct pc_list command = {0};
    char *version = NULL;
    char *out = NULL;

    int status = parse_flags(argc, argv, &options);
    /* What messages call the file being linked. */
    const char *name = options.executable ? options.executable : options.module;
    if (!status && !options.executable) {
        status = pc_python_version(options.python_include, &version);
    }
    if (!status) {
        status = pc_toolchain_open(name, &options.toolchain, &toolchain);
    }
    if (!status) {
        status = pc_find_files(".", ".o", &toolchain, &objects);
    }
    if (!status && objects.len == 0) {
        status = pc_fail(PC_FAILED, "%s: no .o file to link", name);
    }
    if (!status) {
        if (options.executable) {
            out = pc_strdup(options.executable);
        } else {
            char *file = pc_python_extension_file(options.module, version);
            out = pc_format("%s/%s", options.out_dir, file);
            free(file);
        }
        char *dir = pc_directory_of(out);
        status = pc_mkdirs(dir);
        free(dir);
    }
    if (!status) {
        status = add_linker(&options, &toolchain, out, &command);
    }
    if (!status) {
        pc_list_sort(&objects);
        for (size_t i = 0; i < objects.len; i++) {
            pc_list_add(&command, objects.items[i]);
        }
        status = add_libraries(name, &options, &toolchain, &command);
    }
    if (!status) {
        pc_list_add(&command, "-Wl,--build-id=none");
        for (size_t i = 0; i < options.ld.len; i++) {
            pc_list_take(&command, linker_argument(options.ld.items[i]));
        }
        pc_list_take(&command, pc_format("-L%s/lib", toolchain.toolkit));
        if (options.executable) {
            /* The static runtime loads the GPU driver itself, so the program
             * needs no libcudart.so when it runs. */
            const char *runtime[] = {"-Wl,-Bstatic", "-lcudart_static", "-Wl,-Bdynamic", "-ldl", "-lrt", "-lpthread"};
            for (size_t i = 0; i < sizeof runtime / sizeof *runtime; i++) {
                pc_list_add(&command, runtime[i]);
            }
        } else if (options.torch) {
            pc_list_add(&command, "-lcudart");
        } else {
            /* Only a module that calls the runtime needs it when it is
             * imported, and not one that has linked the static runtime. */
            const char *runtime[] = {"-Wl,--as-needed", "-lcudart", "-Wl,--no-as-needed"};
            for (size_t i = 0; i < sizeof runtime / sizeof *runtime; i++) {
                pc_list_add(&command, runtime[i]);
            }
        }
        for (size_t i = 0; i < options.runpaths.len; i++) {
            pc_list_take(&command, pc_format("-Wl,-rpath,%s", options.runpaths.items[i]));
        }

        int exit_status = 0;
        status = pc_run(command.items, toolchain.env.items, NULL, &exit_status);
        if (!status && exit_status != 0) {
            status = pc_fail(exit_status, "%s: the linker exited with status %d", name, exit_status);
        }
        if (!status && !options.executable) {
            status = check_init(&options, out);
        }
        /* A failed link leaves no file behind. */
        if (status && unlink(out) != 0 && errno != ENOENT) {
            pc_fail(PC_FAILED, "cannot remove %s: %s", out, strerror(errno));
        }
    }

    free(out);
    free(version);
    pc_list_free(&command);
    pc_list_free(&objects);
    pc_list_free(&options.ld);
    pc_list_free(&options.alwayslink);
    pc_list_free(&options.device_libs);
    pc_list_free(&options.runpaths);
    pc_list_free(&options.archs);
    pc_toolchain_free(&toolchain);
    return status;
}
