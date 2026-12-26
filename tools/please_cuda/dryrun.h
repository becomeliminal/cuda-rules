/*
 * The steps of one nvcc compile, from nvcc -dryrun, for ptx and host, which
 * run them as separate actions, and for the tests.
 */
#ifndef PLEASE_CUDA_DRYRUN_H
#define PLEASE_CUDA_DRYRUN_H

#include <stddef.h>

#include "please_cuda.h"

/* What nvcc -c runs on a source built without rdc. */
enum pc_step_kind {
    PC_STEP_HOST_PREPROCESS,   /* the host compiler, -E */
    PC_STEP_CUDAFE,            /* cudafe++: the host code with the kernels' launches */
    PC_STEP_DEVICE_PREPROCESS, /* the host compiler, -E for one virtual arch */
    PC_STEP_CICC,              /* cicc: one virtual arch's PTX, and its stub */
    PC_STEP_PTXAS,             /* ptxas: one real arch's machine code, from PTX */
    PC_STEP_PTX_CHECK,         /* ptxas for a virtual arch, which writes nothing: whether the PTX is right */
    PC_STEP_FATBINARY,         /* fatbinary: the machine code and PTX the object ships */
    PC_STEP_REMOVE,            /* rm of a file nvcc is done with */
    PC_STEP_HOST_COMPILE,      /* the host compiler, -c: the object */
};

struct pc_step {
    enum pc_step_kind kind;
    char *line; /* as nvcc printed it, for messages */
    struct pc_list argv;
    char *arch;   /* CICC: the virtual arch, compute_NN; PTXAS: the real one, sm_NN; else NULL */
    char *output; /* the file it writes; NULL for PTX_CHECK and REMOVE */
    char *stub;   /* CICC: the stub it writes; CUDAFE: the stub its output includes; else NULL */
};

struct pc_dryrun {
    char *work;         /* the directory of every file nvcc names itself; "" when parsed only */
    struct pc_list env; /* the steps' environment */
    struct pc_step *steps;
    size_t len;
};

/* pc_dryrun_parse reads what nvcc -dryrun wrote: "#$ " lines, each a variable,
 * added to dryrun->env, or a step. A step of no kind above fails. nvcc names
 * its files <tmpdir>/tmpxft_<8 hex digits of its process id>_..., tmpdir being
 * the TMPDIR it ran with; the digits are written 0, so every action, and every
 * build, names them alike. Any other line is nvcc's own message, printed to
 * stderr. */
int pc_dryrun_parse(const char *src, const char *host_compiler, const char *tmpdir, const char *text,
                    struct pc_dryrun *dryrun);
/* pc_dryrun_open runs the compile's command, writing the object to out, with
 * -dryrun, and parses it. dryrun->work is a new directory. The caller closes
 * the dry run, also after a failure. */
int pc_dryrun_open(const struct pc_compilation *compilation, const char *out, struct pc_dryrun *dryrun);
/* pc_dryrun_close removes the directory and frees the rest. It returns status,
 * or, when that is 0 and the directory cannot be removed, a failure. */
int pc_dryrun_close(struct pc_dryrun *dryrun, int status);
/* pc_dryrun_step runs one step, and checks that it wrote its output. */
int pc_dryrun_step(const struct pc_compilation *compilation, const struct pc_dryrun *dryrun,
                   const struct pc_step *step);
/* pc_dryrun_find is the step of a kind for arch, or NULL. */
const struct pc_step *pc_dryrun_find(const struct pc_dryrun *dryrun, enum pc_step_kind kind, const char *arch);

/* Files given one per GPU generation, as <arch>=<file>. */
struct pc_arch_files {
    struct pc_list archs;
    struct pc_list paths;
};

int pc_arch_files_add(const char *flag, const char *value, struct pc_arch_files *files);
/* pc_arch_files_get is the file given for arch, or NULL. */
const char *pc_arch_files_get(const struct pc_arch_files *files, const char *arch);
/* pc_arch_files_check fails when a file is given for an arch that no step of
 * kind is for. */
int pc_arch_files_check(const char *src, const char *flag, const struct pc_arch_files *files,
                        const struct pc_dryrun *dryrun, enum pc_step_kind kind);
void pc_arch_files_free(struct pc_arch_files *files);

/* pc_copy_file copies a file, replacing to. */
int pc_copy_file(const char *from, const char *to);

/* What ptx writes for the cubin of one real arch is its ptxas command, an
 * argument per line, with these for the PTX it reads and the cubin it writes.
 * So a cubin's inputs are the PTX, that command and the toolkit: none of them
 * changes with the source unless its device code does. */
#define PC_PTX_TOKEN "@PTX@"
#define PC_CUBIN_TOKEN "@CUBIN@"

#endif
