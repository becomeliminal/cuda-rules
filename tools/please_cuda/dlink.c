/*
 * please_cuda dlink: device-links the relocatable objects below the working
 * directory into one object. With nvcc it holds the linked device image and
 * the code that registers it, and its bytes depend on the objects, the
 * libraries and the flags alone, not on the directory it runs in.
 *
 * clang device-links while it links the host objects (pc_clang_link_flags),
 * and has no object that holds the image alone. So with clang this checks that
 * the objects device-link, and writes an object that holds nothing.
 */
#include "please_cuda.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* nvlink names the image after nvcc's output file, so that is always this
 * one, whatever the target's output is called. */
#define IMAGE_NAME "device_link.o"

/* What clang's check links, which nothing reads. */
#define CHECK_NAME "check.o"

struct dlink_flags {
    struct pc_toolchain_flags toolchain;
    const char *out;
    struct pc_list archs;
    struct pc_list device_libs; /* directories that hold the libraries */
    int dlto;
};

/* Parses dlink's flags; every flag but --dlto takes a value. */
static int parse_flags(int argc, char **argv, struct dlink_flags *flags) {
    for (int i = 0; i < argc; i++) {
        const char *flag = argv[i];
        if (strcmp(flag, "--dlto") == 0) {
            flags->dlto = 1;
            continue;
        }
        if (i + 1 >= argc) {
            return pc_fail(PC_USAGE, "dlink: %s needs a value", flag);
        }
        const char *value = argv[++i];
        if (pc_toolchain_flag(flag, value, &flags->toolchain)) {
            continue;
        }
        if (strcmp(flag, "--out") == 0) {
            flags->out = value;
        } else if (strcmp(flag, "--arch") == 0) {
            pc_list_add(&flags->archs, value);
        } else if (strcmp(flag, "--device-libs") == 0) {
            pc_list_add(&flags->device_libs, value);
        } else {
            return pc_fail(PC_USAGE, "dlink: unknown flag %s", flag);
        }
    }
    if (!pc_toolchain_complete(&flags->toolchain) || !flags->out) {
        return pc_fail(PC_USAGE, "dlink needs --toolkit, --device-compiler, --host-compiler, --host-root and --out");
    }
    if (flags->archs.len == 0) {
        return pc_fail(PC_USAGE, "dlink: no GPU generations (set Archs or archs)");
    }
    for (size_t i = 0; i < flags->archs.len; i++) {
        const char *arch = flags->archs.items[i];
        if (!pc_valid_arch(arch) || strncmp(arch, "sm_", 3) != 0) {
            return pc_fail(PC_USAGE, "dlink: device link needs sm_NN archs; got \"%s\"", arch);
        }
    }
    return 0;
}

/* Makes the output's directory, and removes an output an earlier run left, so
 * it is never one of the objects. */
static int prepare_output(const char *out) {
    char *dir = pc_directory_of(out);
    int status = pc_mkdirs(dir);
    free(dir);
    if (!status && unlink(out) != 0 && errno != ENOENT) {
        status = pc_fail(PC_FAILED, "dlink: cannot replace %s: %s", out, strerror(errno));
    }
    return status;
}

/* nvcc's device link, written to image. nvlink writes its command line,
 * library directories included, into the image, so an absolute path would make
 * the image differ from one build directory to the next: toolkit is the
 * toolkit's path relative to this one, with no symlink resolved. */
static void nvcc_command(const struct dlink_flags *flags, const struct pc_toolchain *toolchain, const char *toolkit,
                         const struct pc_list *objects, const struct pc_list *libs, const char *image,
                         struct pc_list *command) {
    pc_list_take(command, pc_format("%s/bin/nvcc", toolkit));
    pc_list_add(command, "-dlink");
    pc_list_add(command, "--compiler-bindir");
    pc_list_add(command, toolchain->host_compiler);
    if (toolchain->host_family == PC_HOST_CLANG) {
        pc_list_add(command, PC_ALLOW_CLANG_HOST);
    }
    /* For the registration code, which goes into shared objects. */
    pc_list_add(command, "-Xcompiler");
    pc_list_add(command, "-fPIC");
    if (flags->dlto) {
        pc_list_add(command, "-dlto");
    }
    for (size_t i = 0; i < flags->archs.len; i++) {
        const char *arch = flags->archs.items[i];
        pc_list_add(command, "-gencode");
        pc_list_take(command, pc_format("arch=compute_%s,code=%s", arch + 3, arch));
    }
    for (size_t i = 0; i < objects->len; i++) {
        pc_list_add(command, objects->items[i]);
    }
    for (size_t i = 0; i < libs->len; i++) {
        pc_list_add(command, libs->items[i]);
    }
    /* The device runtime: nvlink needs it to compile LTO code. */
    pc_list_take(command, pc_format("-L%s/lib", toolkit));
    pc_list_add(command, "-lcudadevrt");
    pc_list_add(command, "-o");
    pc_list_add(command, image);
}

/* clang's link of the objects into another one, their device code with them:
 * it fails when a device symbol is undefined, as nvcc's device link does. */
static void clang_check_command(const struct dlink_flags *flags, const struct pc_toolchain *toolchain,
                                const struct pc_list *objects, const struct pc_list *libs, const char *checked,
                                struct pc_list *command) {
    pc_list_add(command, toolchain->host_compiler);
    pc_list_add(command, "-r");
    pc_clang_link_flags(toolchain->toolkit, flags->dlto, &flags->archs, command);
    pc_list_add(command, "-fPIC");
    pc_list_add(command, "-o");
    pc_list_add(command, checked);
    for (size_t i = 0; i < objects->len; i++) {
        pc_list_add(command, objects->items[i]);
    }
    for (size_t i = 0; i < libs->len; i++) {
        pc_list_add(command, libs->items[i]);
    }
}

/* Runs a command of dlink's in this directory; name is the compiler's, for
 * messages. */
static int run(const struct pc_list *command, const struct pc_toolchain *toolchain, const char *name) {
    int exit_status = 0;
    int status = pc_run(command->items, toolchain->env.items, NULL, &exit_status);
    if (!status && exit_status != 0) {
        status = pc_fail(exit_status, "dlink: %s exited with status %d", name, exit_status);
    }
    return status;
}

/* Makes a new directory in TMPDIR (or /tmp). */
static int make_scratch(char **scratch) {
    const char *tmp = getenv("TMPDIR");
    if (!tmp || !*tmp) {
        tmp = "/tmp";
    }
    char *path = pc_format("%s/please_cuda.XXXXXX", tmp);
    if (!mkdtemp(path)) {
        int error = errno;
        free(path);
        return pc_fail(PC_FAILED, "dlink: cannot make a directory in %s: %s", tmp, strerror(error));
    }
    *scratch = path;
    return 0;
}

int pc_dlink(int argc, char **argv) {
    struct dlink_flags flags = {0};
    struct pc_toolchain toolchain = {0};
    struct pc_list objects = {0};
    struct pc_list libs = {0};
    struct pc_list command = {0};
    char *toolkit = NULL;
    char *scratch = NULL;
    char *image = NULL;
    char *checked = NULL;
    char *linked = NULL;
    size_t linked_len = 0;

    int status = parse_flags(argc, argv, &flags);
    if (!status) {
        status = pc_toolchain_open("dlink", &flags.toolchain, &toolchain);
    }
    if (!status) {
        status = prepare_output(flags.out);
    }
    if (!status) {
        status = pc_find_files(".", ".o", &toolchain, &objects);
    }
    if (!status && objects.len == 0) {
        status = pc_fail(PC_FAILED, "dlink: no objects");
    }
    if (!status) {
        status = pc_find_device_libs(&flags.device_libs, &toolchain, &libs);
    }
    if (!status) {
        pc_list_sort(&objects);
        status = make_scratch(&scratch);
    }
    if (!status) {
        image = pc_format("%s/" IMAGE_NAME, scratch);
        checked = pc_format("%s/" CHECK_NAME, scratch);
    }
    if (!status && toolchain.device_compiler == PC_DEVICE_NVCC) {
        status = pc_relative(flags.toolchain.toolkit, &toolkit);
        if (!status) {
            nvcc_command(&flags, &toolchain, toolkit, &objects, &libs, image, &command);
            status = run(&command, &toolchain, PC_DEVICE_NVCC_NAME);
        }
    } else if (!status) {
        clang_check_command(&flags, &toolchain, &objects, &libs, checked, &command);
        status = run(&command, &toolchain, PC_DEVICE_CLANG_NAME);
        if (!status) {
            const char *empty[] = {toolchain.host_compiler, "-c", "-x", "c", "/dev/null", "-o", image};
            pc_list_free(&command);
            for (size_t i = 0; i < sizeof empty / sizeof *empty; i++) {
                pc_list_add(&command, empty[i]);
            }
            status = run(&command, &toolchain, PC_DEVICE_CLANG_NAME);
        }
    }
    if (!status) {
        status = pc_read_file(image, &linked, &linked_len);
    }
    if (!status) {
        status = pc_write_file(flags.out, linked, linked_len);
        /* A copy that stopped part way is not left behind. */
        if (status && unlink(flags.out) != 0 && errno != ENOENT) {
            pc_fail(PC_FAILED, "dlink: cannot remove %s: %s", flags.out, strerror(errno));
        }
    }

    const char *files[] = {image, checked};
    for (size_t i = 0; i < sizeof files / sizeof *files; i++) {
        if (files[i] && unlink(files[i]) != 0 && errno != ENOENT && !status) {
            status = pc_fail(PC_FAILED, "dlink: cannot remove %s: %s", files[i], strerror(errno));
        }
    }
    if (scratch && rmdir(scratch) != 0 && !status) {
        status = pc_fail(PC_FAILED, "dlink: cannot remove %s: %s", scratch, strerror(errno));
    }
    free(linked);
    free(checked);
    free(image);
    free(scratch);
    free(toolkit);
    pc_list_free(&command);
    pc_list_free(&objects);
    pc_list_free(&libs);
    pc_list_free(&flags.device_libs);
    pc_list_free(&flags.archs);
    pc_toolchain_free(&toolchain);
    return status;
}
