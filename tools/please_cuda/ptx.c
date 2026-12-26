/*
 * please_cuda ptx: a .cu source's compile up to its PTX. It runs nvcc's steps
 * that read the source: cudafe++, which writes the host code, and cicc, which
 * writes the PTX of each virtual arch and the stub the host code includes. It
 * records the ptxas command that makes each real arch's machine code.
 *
 * cudafe++ is here, and not in host, because cicc reads the module id it
 * writes: two actions would have to run it, or a third to run between them.
 */
#include "dryrun.h"

#include <stdlib.h>
#include <string.h>

/* Parses ptx's flags; every flag takes a value. */
static int parse_flags(int argc, char **argv, struct pc_compilation_flags *compilation, struct pc_arch_files *ptx,
                       struct pc_arch_files *ptxas, const char **host_code, const char **stub) {
    for (int i = 0; i < argc; i += 2) {
        const char *flag = argv[i];
        if (i + 1 >= argc) {
            return pc_fail(PC_USAGE, "ptx: %s needs a value", flag);
        }
        const char *value = argv[i + 1];
        int status = 0;
        if (pc_compilation_flag(flag, value, compilation)) {
            continue;
        }
        if (strcmp(flag, "--ptx") == 0) {
            status = pc_arch_files_add(flag, value, ptx);
        } else if (strcmp(flag, "--ptxas") == 0) {
            status = pc_arch_files_add(flag, value, ptxas);
        } else if (strcmp(flag, "--host-code") == 0) {
            *host_code = value;
        } else if (strcmp(flag, "--stub") == 0) {
            *stub = value;
        } else {
            status = pc_fail(PC_USAGE, "ptx: unknown flag %s", flag);
        }
        if (status) {
            return status;
        }
    }
    if (!pc_compilation_complete(compilation) || !*host_code || !*stub) {
        return pc_fail(PC_USAGE, "ptx needs " PC_COMPILATION_FLAGS ", --host-code and --stub");
    }
    return 0;
}

/* Copies a file a step wrote to the output at path. */
static int write_output(const char *from, const char *path) {
    char *absolute = NULL;
    int status = pc_prepare_output(path, &absolute);
    if (!status) {
        status = pc_copy_file(from, absolute);
    }
    free(absolute);
    return status;
}

/* Writes a ptxas step's command to path, its PTX and its cubin as tokens. */
static int write_command(const struct pc_dryrun *dryrun, const struct pc_step *step, const char *path) {
    char *text = pc_strdup("");
    for (size_t i = 0; i < step->argv.len; i++) {
        const char *word = step->argv.items[i];
        if (strcmp(word, step->output) == 0) {
            word = PC_CUBIN_TOKEN;
        }
        for (size_t j = 0; j < dryrun->len; j++) {
            if (dryrun->steps[j].kind == PC_STEP_CICC && strcmp(word, dryrun->steps[j].output) == 0) {
                word = PC_PTX_TOKEN;
            }
        }
        char *longer = pc_format("%s%s\n", text, word);
        free(text);
        text = longer;
    }
    char *absolute = NULL;
    int status = pc_prepare_output(path, &absolute);
    if (!status) {
        status = pc_write_file(absolute, text, strlen(text));
    }
    free(absolute);
    free(text);
    return status;
}

/* Runs one of nvcc's steps, or records it for the cubin action, and writes
 * the output of ptx it makes. What is left are host's steps. */
static int run_step(const struct pc_compilation *compilation, const struct pc_dryrun *dryrun,
                    const struct pc_step *step, const struct pc_arch_files *ptx, const struct pc_arch_files *ptxas,
                    const char *host_code) {
    if (step->kind == PC_STEP_HOST_PREPROCESS || step->kind == PC_STEP_DEVICE_PREPROCESS ||
        step->kind == PC_STEP_PTX_CHECK) {
        return pc_dryrun_step(compilation, dryrun, step);
    }
    if (step->kind == PC_STEP_CUDAFE) {
        int status = pc_dryrun_step(compilation, dryrun, step);
        return status ? status : write_output(step->output, host_code);
    }
    if (step->kind == PC_STEP_CICC) {
        const char *path = pc_arch_files_get(ptx, step->arch);
        if (!path) {
            return pc_fail(PC_USAGE, "%s: no --ptx for %s, which nvcc compiles it for", compilation->src, step->arch);
        }
        int status = pc_dryrun_step(compilation, dryrun, step);
        return status ? status : write_output(step->output, path);
    }
    if (step->kind == PC_STEP_PTXAS) {
        const char *path = pc_arch_files_get(ptxas, step->arch);
        if (!path) {
            return pc_fail(PC_USAGE, "%s: no --ptxas for %s, which nvcc compiles it for", compilation->src, step->arch);
        }
        return write_command(dryrun, step, path);
    }
    return 0;
}

/* The stub the host code includes: that of the virtual arch cudafe++ was given
 * the stub of, which is the last. */
static int write_stub(const struct pc_compilation *compilation, const struct pc_dryrun *dryrun, const char *path) {
    const char *stub = NULL;
    for (size_t i = 0; i < dryrun->len; i++) {
        if (dryrun->steps[i].kind == PC_STEP_CUDAFE) {
            stub = dryrun->steps[i].stub;
        }
    }
    if (!stub) {
        return pc_fail(PC_FAILED, "%s: nvcc -dryrun listed no cudafe++", compilation->src);
    }
    char *from = pc_format("%s/%s", dryrun->work, stub);
    int status = write_output(from, path);
    free(from);
    return status;
}

int pc_ptx(int argc, char **argv) {
    struct pc_compilation_flags flags = {0};
    struct pc_compilation compilation = {0};
    struct pc_arch_files ptx = {0};
    struct pc_arch_files ptxas = {0};
    struct pc_dryrun dryrun = {0};
    const char *host_code = NULL;
    const char *stub = NULL;

    int status = parse_flags(argc, argv, &flags, &ptx, &ptxas, &host_code, &stub);
    if (!status) {
        status = pc_compilation_open(&flags, &compilation);
    }
    if (!status) {
        /* No step this action runs writes the object. */
        status = pc_dryrun_open(&compilation, "object.o", &dryrun);
    }
    if (!status) {
        status = pc_arch_files_check(compilation.src, "--ptx", &ptx, &dryrun, PC_STEP_CICC);
    }
    if (!status) {
        status = pc_arch_files_check(compilation.src, "--ptxas", &ptxas, &dryrun, PC_STEP_PTXAS);
    }
    for (size_t i = 0; !status && i < dryrun.len; i++) {
        status = run_step(&compilation, &dryrun, &dryrun.steps[i], &ptx, &ptxas, host_code);
    }
    if (!status) {
        status = write_stub(&compilation, &dryrun, stub);
    }

    status = pc_dryrun_close(&dryrun, status);
    pc_arch_files_free(&ptxas);
    pc_arch_files_free(&ptx);
    pc_compilation_free(&compilation);
    return status;
}
