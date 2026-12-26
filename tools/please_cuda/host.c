/*
 * please_cuda host: the end of a .cu source's compile. It embeds the device
 * code its cubin actions made in the host code its ptx action made, and
 * compiles the object, as nvcc does: the object is the same bytes as
 * compile's.
 */
#include "dryrun.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Parses host's flags; every flag takes a value. */
static int parse_flags(int argc, char **argv, struct pc_compilation_flags *compilation, struct pc_arch_files *ptx,
                       struct pc_arch_files *cubin, const char **host_code, const char **stub, const char **out) {
    for (int i = 0; i < argc; i += 2) {
        const char *flag = argv[i];
        if (i + 1 >= argc) {
            return pc_fail(PC_USAGE, "host: %s needs a value", flag);
        }
        const char *value = argv[i + 1];
        int status = 0;
        if (pc_compilation_flag(flag, value, compilation)) {
            continue;
        }
        if (strcmp(flag, "--ptx") == 0) {
            status = pc_arch_files_add(flag, value, ptx);
        } else if (strcmp(flag, "--cubin") == 0) {
            status = pc_arch_files_add(flag, value, cubin);
        } else if (strcmp(flag, "--host-code") == 0) {
            *host_code = value;
        } else if (strcmp(flag, "--stub") == 0) {
            *stub = value;
        } else if (strcmp(flag, "--out") == 0) {
            *out = value;
        } else {
            status = pc_fail(PC_USAGE, "host: unknown flag %s", flag);
        }
        if (status) {
            return status;
        }
    }
    if (!pc_compilation_complete(compilation) || !*host_code || !*stub || !*out) {
        return pc_fail(PC_USAGE, "host needs " PC_COMPILATION_FLAGS ", --host-code, --stub and --out");
    }
    return 0;
}

/* Whether fatbinary puts the file at path in the object. */
static int is_embedded(const struct pc_dryrun *dryrun, const char *path) {
    char *file = pc_format(",file=%s", path);
    size_t file_len = strlen(file);
    int embedded = 0;
    for (size_t i = 0; i < dryrun->len; i++) {
        const struct pc_list *argv = &dryrun->steps[i].argv;
        for (size_t j = 0; dryrun->steps[i].kind == PC_STEP_FATBINARY && j < argv->len; j++) {
            size_t len = strlen(argv->items[j]);
            embedded |= len >= file_len && strcmp(argv->items[j] + len - file_len, file) == 0;
        }
    }
    free(file);
    return embedded;
}

/* Puts the files the other actions made where nvcc's own steps would have. */
static int place_inputs(const struct pc_compilation *compilation, const struct pc_dryrun *dryrun,
                        const struct pc_arch_files *ptx, const struct pc_arch_files *cubin, const char *host_code,
                        const char *stub) {
    int status = 0;
    for (size_t i = 0; !status && i < dryrun->len; i++) {
        const struct pc_step *step = &dryrun->steps[i];
        if (step->kind == PC_STEP_CUDAFE) {
            char *path = pc_format("%s/%s", dryrun->work, step->stub);
            status = pc_copy_file(host_code, step->output);
            if (!status) {
                status = pc_copy_file(stub, path);
            }
            free(path);
        } else if ((step->kind == PC_STEP_CICC || step->kind == PC_STEP_PTXAS) && is_embedded(dryrun, step->output)) {
            const char *flag = step->kind == PC_STEP_CICC ? "--ptx" : "--cubin";
            const char *file = pc_arch_files_get(step->kind == PC_STEP_CICC ? ptx : cubin, step->arch);
            status = file ? pc_copy_file(file, step->output)
                          : pc_fail(PC_USAGE, "%s: no %s for %s, which the object holds", compilation->src, flag,
                                    step->arch);
        }
    }
    return status;
}

int pc_host(int argc, char **argv) {
    struct pc_compilation_flags flags = {0};
    struct pc_compilation compilation = {0};
    struct pc_arch_files ptx = {0};
    struct pc_arch_files cubin = {0};
    struct pc_dryrun dryrun = {0};
    const char *host_code = NULL;
    const char *stub = NULL;
    const char *out = NULL;
    char *out_path = NULL;

    int status = parse_flags(argc, argv, &flags, &ptx, &cubin, &host_code, &stub, &out);
    if (!status) {
        status = pc_compilation_open(&flags, &compilation);
    }
    if (!status) {
        status = pc_prepare_output(out, &out_path);
    }
    if (!status) {
        status = pc_dryrun_open(&compilation, out_path, &dryrun);
    }
    if (!status) {
        status = pc_arch_files_check(compilation.src, "--ptx", &ptx, &dryrun, PC_STEP_CICC);
    }
    if (!status) {
        status = pc_arch_files_check(compilation.src, "--cubin", &cubin, &dryrun, PC_STEP_PTXAS);
    }
    if (!status) {
        status = place_inputs(&compilation, &dryrun, &ptx, &cubin, host_code, stub);
    }
    for (size_t i = 0; !status && i < dryrun.len; i++) {
        const struct pc_step *step = &dryrun.steps[i];
        if (step->kind == PC_STEP_FATBINARY || step->kind == PC_STEP_HOST_COMPILE) {
            status = pc_dryrun_step(&compilation, &dryrun, step);
        }
    }
    /* A failure leaves no output behind. */
    if (status && out_path && unlink(out_path) != 0 && errno != ENOENT) {
        pc_fail(PC_FAILED, "cannot remove %s: %s", out_path, strerror(errno));
    }

    status = pc_dryrun_close(&dryrun, status);
    free(out_path);
    pc_arch_files_free(&cubin);
    pc_arch_files_free(&ptx);
    pc_compilation_free(&compilation);
    return status;
}
