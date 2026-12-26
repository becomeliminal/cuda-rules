/*
 * please_cuda cubin: one real arch's machine code, from the PTX of a .cu
 * source, with the ptxas command ptx recorded. It reads nothing of the source,
 * so a change that leaves the PTX as it was does not run it.
 */
#include "dryrun.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Parses cubin's flags; every flag takes a value. */
static int parse_flags(int argc, char **argv, const char **toolkit, const char **ptxas, const char **ptx,
                       const char **out) {
    for (int i = 0; i < argc; i += 2) {
        const char *flag = argv[i];
        if (i + 1 >= argc) {
            return pc_fail(PC_USAGE, "cubin: %s needs a value", flag);
        }
        const char *value = argv[i + 1];
        if (strcmp(flag, "--toolkit") == 0) {
            *toolkit = value;
        } else if (strcmp(flag, "--ptxas") == 0) {
            *ptxas = value;
        } else if (strcmp(flag, "--ptx") == 0) {
            *ptx = value;
        } else if (strcmp(flag, "--out") == 0) {
            *out = value;
        } else {
            return pc_fail(PC_USAGE, "cubin: unknown flag %s", flag);
        }
    }
    if (!*toolkit || !*ptxas || !*ptx || !*out) {
        return pc_fail(PC_USAGE, "cubin needs --toolkit, --ptxas, --ptx and --out");
    }
    return 0;
}

/* Reads the command ptx recorded at path, its tokens replaced. */
static int read_command(const char *path, const char *ptx, const char *out, struct pc_list *command) {
    char *text = NULL;
    size_t len = 0;
    int status = pc_read_file(path, &text, &len);
    if (!status && (len == 0 || text[len - 1] != '\n' || memchr(text, '\0', len))) {
        status = pc_fail(PC_FAILED, "%s: not a command please_cuda ptx recorded", path);
    }
    for (char *line = text; !status && line < text + len;) {
        char *end = strchr(line, '\n');
        *end = '\0';
        if (strcmp(line, PC_PTX_TOKEN) == 0) {
            pc_list_add(command, ptx);
        } else if (strcmp(line, PC_CUBIN_TOKEN) == 0) {
            pc_list_add(command, out);
        } else {
            pc_list_add(command, line);
        }
        line = end + 1;
    }
    free(text);
    return status;
}

int pc_cubin(int argc, char **argv) {
    const char *toolkit = NULL;
    const char *ptxas = NULL;
    const char *ptx = NULL;
    const char *out = NULL;
    char *toolkit_dir = NULL;
    char *out_path = NULL;
    struct pc_list command = {0};
    struct pc_list env = {0};

    int status = parse_flags(argc, argv, &toolkit, &ptxas, &ptx, &out);
    if (!status) {
        toolkit_dir = realpath(toolkit, NULL);
        if (!toolkit_dir) {
            status = pc_fail(PC_FAILED, "%s: the toolkit %s: %s", ptx, toolkit, strerror(errno));
        }
    }
    if (!status) {
        status = pc_prepare_output(out, &out_path);
    }
    if (!status) {
        status = read_command(ptxas, ptx, out_path, &command);
    }
    if (!status) {
        pc_environment(toolkit_dir, &env);
        int exit_status = 0;
        status = pc_run(command.items, env.items, NULL, &exit_status);
        if (!status && exit_status != 0) {
            status = pc_fail(exit_status, "%s: ptxas exited with status %d", ptx, exit_status);
        }
    }
    if (!status && access(out_path, F_OK) != 0) {
        status = pc_fail(PC_FAILED, "%s: ptxas did not write %s", ptx, out);
    }
    /* A failure leaves no output behind. */
    if (status && out_path && unlink(out_path) != 0 && errno != ENOENT) {
        pc_fail(PC_FAILED, "cannot remove %s: %s", out_path, strerror(errno));
    }

    pc_list_free(&env);
    pc_list_free(&command);
    free(out_path);
    free(toolkit_dir);
    return status;
}
