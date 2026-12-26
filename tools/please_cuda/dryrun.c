/*
 * nvcc -dryrun: the steps of a compile as nvcc lists them, sorted into their
 * kinds and run one by one. nvcc writes each step as a shell command, on a
 * line of stderr that starts "#$ ".
 */
#include "dryrun.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LINE_PREFIX "#$ "
/* How nvcc names its own files: this, 8 hex digits of its process id, "_". */
#define TEMPORARY "tmpxft_"
#define PID_DIGITS 8

#define NAME_CHARACTERS "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_"

static int unrecognised(const char *line) {
    return pc_fail(PC_FAILED, "unrecognised nvcc -dryrun step: %s", line);
}

/* The value of name in env, a list of <name>=<value>, or NULL. */
static const char *variable(const struct pc_list *env, const char *name, size_t name_len) {
    for (size_t i = 0; i < env->len; i++) {
        if (strncmp(env->items[i], name, name_len) == 0 && env->items[i][name_len] == '=') {
            return env->items[i] + name_len + 1;
        }
    }
    return NULL;
}

/* Sets the variable of assignment, <name>=<value>, in env. */
static void set_variable(struct pc_list *env, const char *assignment) {
    size_t name_len = strcspn(assignment, "=");
    for (size_t i = 0; i < env->len; i++) {
        if (strncmp(env->items[i], assignment, name_len + 1) == 0) {
            free(env->items[i]);
            env->items[i] = pc_strdup(assignment);
            return;
        }
    }
    pc_list_add(env, assignment);
}

/* Appends len bytes to the word. */
static void extend(char **word, const char *bytes, size_t len) {
    char *longer = pc_format("%s%.*s", *word ? *word : "", (int)len, bytes);
    free(*word);
    *word = longer;
}

/* Splits a step into words as sh does, up to a redirection: with --threads,
 * nvcc sends each step's messages to files, and here they go to stderr.
 * Anything else sh would act on, such as a pipe or a variable nvcc did not
 * set, is no step this knows. */
static int split_words(const char *line, const struct pc_list *env, struct pc_list *words) {
    char *word = NULL;
    int quoted = 0; /* within double quotes */
    const char *p = line;
    for (; *p; p++) {
        if (*p == '"') {
            quoted = !quoted;
            extend(&word, "", 0);
        } else if (*p == '\\' && p[1] && (!quoted || strchr("\"\\$`", p[1]))) {
            p++;
            extend(&word, p, 1);
        } else if (*p == '$') {
            size_t name_len = strspn(p + 1, NAME_CHARACTERS);
            const char *value = name_len ? variable(env, p + 1, name_len) : NULL;
            if (!value) {
                break;
            }
            extend(&word, value, strlen(value));
            p += name_len;
        } else if (quoted) {
            if (*p == '`') {
                break;
            }
            extend(&word, p, 1);
        } else if (*p == ' ' || *p == '\t') {
            if (word) {
                pc_list_take(words, word);
                word = NULL;
            }
        } else if (*p == '>' || (*p == '2' && p[1] == '>' && !word)) {
            /* A redirection: the command's words end here. */
            p = "";
            break;
        } else if (strchr("'`|&;<()*?[", *p) || (!word && strchr("#~", *p))) {
            break;
        } else {
            extend(&word, p, 1);
        }
    }
    if (word) {
        pc_list_take(words, word);
    }
    return *p || quoted || words->len == 0 ? unrecognised(line) : 0;
}

/* The word after flag, or NULL. */
static const char *value_of(const struct pc_list *argv, const char *flag) {
    for (size_t i = 1; i + 1 < argv->len; i++) {
        if (strcmp(argv->items[i], flag) == 0) {
            return argv->items[i + 1];
        }
    }
    return NULL;
}

/* The rest of the first word that starts with prefix, or NULL. */
static const char *value_joined(const struct pc_list *argv, const char *prefix) {
    size_t len = strlen(prefix);
    for (size_t i = 1; i < argv->len; i++) {
        if (strncmp(argv->items[i], prefix, len) == 0) {
            return argv->items[i] + len;
        }
    }
    return NULL;
}

static int has_word(const struct pc_list *argv, const char *word) {
    for (size_t i = 1; i < argv->len; i++) {
        if (strcmp(argv->items[i], word) == 0) {
            return 1;
        }
    }
    return 0;
}

static char *copy_or_null(const char *s) {
    return s ? pc_strdup(s) : NULL;
}

/* Finds the kind of a step split into words, and what it is for and writes. */
static int classify(const char *host_compiler, struct pc_step *step) {
    const struct pc_list *argv = &step->argv;
    const char *slash = strrchr(argv->items[0], '/');
    const char *program = slash ? slash + 1 : argv->items[0];
    const char *output = value_of(argv, "-o");
    if (strcmp(argv->items[0], host_compiler) == 0 && has_word(argv, "-E")) {
        step->kind = value_joined(argv, "-D__CUDA_ARCH__=") ? PC_STEP_DEVICE_PREPROCESS : PC_STEP_HOST_PREPROCESS;
    } else if (strcmp(argv->items[0], host_compiler) == 0 && has_word(argv, "-c")) {
        step->kind = PC_STEP_HOST_COMPILE;
    } else if (strcmp(program, "cudafe++") == 0) {
        step->kind = PC_STEP_CUDAFE;
        output = value_of(argv, "--gen_c_file_name");
        step->stub = copy_or_null(value_of(argv, "--stub_file_name"));
    } else if (strcmp(program, "cicc") == 0) {
        step->kind = PC_STEP_CICC;
        step->arch = copy_or_null(value_of(argv, "-arch"));
        step->stub = copy_or_null(value_of(argv, "--stub_file_name"));
    } else if (strcmp(program, "ptxas") == 0 && value_joined(argv, "-arch=compute_") && !output) {
        step->kind = PC_STEP_PTX_CHECK;
        return 0;
    } else if (strcmp(program, "ptxas") == 0) {
        step->kind = PC_STEP_PTXAS;
        step->arch = copy_or_null(value_joined(argv, "-arch="));
    } else if (strcmp(program, "fatbinary") == 0) {
        step->kind = PC_STEP_FATBINARY;
        output = value_joined(argv, "--embedded-fatbin=");
    } else if (strcmp(program, "rm") == 0) {
        step->kind = PC_STEP_REMOVE;
        return 0;
    } else {
        return unrecognised(step->line);
    }
    step->output = copy_or_null(output);
    int has_arch = step->kind != PC_STEP_CICC && step->kind != PC_STEP_PTXAS;
    int has_stub = step->kind != PC_STEP_CICC && step->kind != PC_STEP_CUDAFE;
    if (!step->output || (!has_arch && !step->arch) || (!has_stub && !step->stub)) {
        return unrecognised(step->line);
    }
    return 0;
}

/* Writes 0 over the process id when name is one of nvcc's files. */
static void zero_process_id(char *name) {
    size_t prefix_len = strlen(TEMPORARY);
    if (strncmp(name, TEMPORARY, prefix_len) == 0 && strspn(name + prefix_len, "0123456789abcdef") == PID_DIGITS &&
        name[prefix_len + PID_DIGITS] == '_') {
        memset(name + prefix_len, '0', PID_DIGITS);
    }
}

/* Zeroes the process id in the names nvcc made up, and in no other: those of
 * the files directly in tmpdir, wherever a word holds one, and the two it
 * writes without their directory. A source, a directory or a flag may hold a
 * name of the same shape, and keeps it. */
static void zero_process_ids(const struct pc_list *argv, const char *tmpdir) {
    static const char *const bare[] = {"--stub_file_name", "--include_file_name"};
    char *directory = pc_format("%s/", tmpdir);
    size_t directory_len = strlen(directory);
    for (size_t i = 1; i < argv->len; i++) {
        for (char *p = strstr(argv->items[i], directory); p; p = strstr(p + directory_len, directory)) {
            zero_process_id(p + directory_len);
        }
        for (size_t j = 0; j < sizeof bare / sizeof *bare; j++) {
            if (strcmp(argv->items[i - 1], bare[j]) == 0) {
                zero_process_id(argv->items[i]);
            }
        }
    }
    free(directory);
}

int pc_dryrun_parse(const char *src, const char *host_compiler, const char *tmpdir, const char *text,
                    struct pc_dryrun *dryrun) {
    char *copy = pc_strdup(text);
    int status = 0;
    for (char *line = copy; !status && *line;) {
        char *end = line + strcspn(line, "\n");
        char *next = *end ? end + 1 : end;
        while (end > line && (end[-1] == ' ' || end[-1] == '\r')) {
            end--;
        }
        *end = '\0';
        if (strncmp(line, LINE_PREFIX, strlen(LINE_PREFIX)) != 0) {
            if (*line) {
                fprintf(stderr, "%s\n", line);
            }
            line = next;
            continue;
        }
        const char *command = line + strlen(LINE_PREFIX);
        size_t name_len = strspn(command, NAME_CHARACTERS);
        if (name_len > 0 && command[name_len] == '=') {
            set_variable(&dryrun->env, command);
        } else {
            dryrun->steps = pc_realloc(dryrun->steps, (dryrun->len + 1) * sizeof *dryrun->steps);
            struct pc_step *step = &dryrun->steps[dryrun->len++];
            *step = (struct pc_step){.line = pc_strdup(command)};
            status = split_words(command, &dryrun->env, &step->argv);
            if (!status) {
                zero_process_ids(&step->argv, tmpdir);
                status = classify(host_compiler, step);
            }
        }
        line = next;
    }
    free(copy);
    if (!status && dryrun->len == 0) {
        status = pc_fail(PC_FAILED, "%s: nvcc -dryrun listed no steps", src);
    }
    return status;
}

/* Makes a new directory in $TMPDIR, where nvcc makes its files. */
static int make_work(char **work) {
    const char *tmpdir = getenv("TMPDIR");
    char *relative = pc_format("%s/please_cuda.XXXXXX", tmpdir && *tmpdir ? tmpdir : "/tmp");
    char *pattern = NULL;
    int status = pc_absolute(relative, &pattern);
    if (!status && !mkdtemp(pattern)) {
        status = pc_fail(PC_FAILED, "cannot make a directory in %s: %s", tmpdir && *tmpdir ? tmpdir : "/tmp",
                         strerror(errno));
    }
    if (!status) {
        *work = pattern;
        pattern = NULL;
    }
    free(pattern);
    free(relative);
    return status;
}

int pc_dryrun_open(const struct pc_compilation *compilation, const char *out, struct pc_dryrun *dryrun) {
    const char *src = compilation->src;
    if (compilation->language != PC_CUDA || compilation->toolchain.device_compiler != PC_DEVICE_NVCC) {
        return pc_fail(PC_USAGE, "%s: only a .cu source that nvcc compiles is compiled in steps", src);
    }
    int status = make_work(&dryrun->work);
    if (status) {
        return status;
    }
    for (size_t i = 0; i < compilation->toolchain.env.len; i++) {
        pc_list_add(&dryrun->env, compilation->toolchain.env.items[i]);
    }
    char *tmpdir = pc_format("TMPDIR=%s", dryrun->work);
    set_variable(&dryrun->env, tmpdir);
    free(tmpdir);

    struct pc_list command = {0};
    for (size_t i = 0; i < compilation->command.len; i++) {
        pc_list_add(&command, compilation->command.items[i]);
    }
    const char *tail[] = {"-dryrun", "-c", src, "-o", out};
    for (size_t i = 0; i < sizeof tail / sizeof *tail; i++) {
        pc_list_add(&command, tail[i]);
    }
    char *listing = pc_format("%s/dryrun.txt", dryrun->work);
    char *text = NULL;
    size_t len = 0;
    int exit_status = 0;
    status = pc_run_stderr(command.items, dryrun->env.items, compilation->mirror, listing, &exit_status);
    if (!status) {
        status = pc_read_file(listing, &text, &len);
    }
    if (!status && exit_status != 0) {
        fputs(text, stderr);
        status = pc_fail(exit_status, "%s: nvcc -dryrun exited with status %d", src, exit_status);
    }
    if (!status) {
        status = pc_dryrun_parse(src, compilation->toolchain.host_compiler, dryrun->work, text, dryrun);
    }
    free(text);
    free(listing);
    pc_list_free(&command);
    return status;
}

/* Removes the working directory. Every step writes its files directly in it,
 * so one that holds a directory cannot be removed. */
static int remove_work(const char *work) {
    DIR *entries = opendir(work);
    if (!entries) {
        return pc_fail(PC_FAILED, "cannot list %s: %s", work, strerror(errno));
    }
    for (struct dirent *entry = readdir(entries); entry; entry = readdir(entries)) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        char *path = pc_format("%s/%s", work, entry->d_name);
        int removed = unlink(path);
        int error = errno;
        if (removed != 0) {
            closedir(entries);
            int status = pc_fail(PC_FAILED, "cannot remove %s: %s", path, strerror(error));
            free(path);
            return status;
        }
        free(path);
    }
    closedir(entries);
    if (rmdir(work) != 0) {
        return pc_fail(PC_FAILED, "cannot remove %s: %s", work, strerror(errno));
    }
    return 0;
}

int pc_dryrun_close(struct pc_dryrun *dryrun, int status) {
    if (dryrun->work) {
        int removed = remove_work(dryrun->work);
        status = status ? status : removed;
    }
    for (size_t i = 0; i < dryrun->len; i++) {
        free(dryrun->steps[i].line);
        free(dryrun->steps[i].arch);
        free(dryrun->steps[i].output);
        free(dryrun->steps[i].stub);
        pc_list_free(&dryrun->steps[i].argv);
    }
    free(dryrun->steps);
    free(dryrun->work);
    pc_list_free(&dryrun->env);
    return status;
}

int pc_dryrun_step(const struct pc_compilation *compilation, const struct pc_dryrun *dryrun,
                   const struct pc_step *step) {
    int exit_status = 0;
    int status = pc_run(step->argv.items, dryrun->env.items, compilation->mirror, &exit_status);
    if (status) {
        return status;
    }
    if (exit_status != 0) {
        fprintf(stderr, "%s\n", step->line);
        return pc_fail(exit_status, "%s: %s exited with status %d", compilation->src, step->argv.items[0], exit_status);
    }
    if (step->output && access(step->output, F_OK) != 0) {
        return pc_fail(PC_FAILED, "%s: %s did not write %s", compilation->src, step->argv.items[0], step->output);
    }
    return 0;
}

const struct pc_step *pc_dryrun_find(const struct pc_dryrun *dryrun, enum pc_step_kind kind, const char *arch) {
    for (size_t i = 0; i < dryrun->len; i++) {
        const struct pc_step *step = &dryrun->steps[i];
        if (step->kind == kind && strcmp(step->arch, arch) == 0) {
            return step;
        }
    }
    return NULL;
}

int pc_arch_files_add(const char *flag, const char *value, struct pc_arch_files *files) {
    const char *equals = strchr(value, '=');
    if (!equals || equals == value || !equals[1]) {
        return pc_fail(PC_USAGE, "%s %s: not <arch>=<file>", flag, value);
    }
    char *arch = pc_format("%.*s", (int)(equals - value), value);
    if (pc_arch_files_get(files, arch)) {
        int status = pc_fail(PC_USAGE, "%s: %s is given twice", flag, arch);
        free(arch);
        return status;
    }
    pc_list_take(&files->archs, arch);
    pc_list_add(&files->paths, equals + 1);
    return 0;
}

const char *pc_arch_files_get(const struct pc_arch_files *files, const char *arch) {
    for (size_t i = 0; i < files->archs.len; i++) {
        if (strcmp(files->archs.items[i], arch) == 0) {
            return files->paths.items[i];
        }
    }
    return NULL;
}

int pc_arch_files_check(const char *src, const char *flag, const struct pc_arch_files *files,
                        const struct pc_dryrun *dryrun, enum pc_step_kind kind) {
    for (size_t i = 0; i < files->archs.len; i++) {
        if (!pc_dryrun_find(dryrun, kind, files->archs.items[i])) {
            return pc_fail(PC_USAGE, "%s: %s is given for %s, which the source is not compiled for", src, flag,
                           files->archs.items[i]);
        }
    }
    return 0;
}

void pc_arch_files_free(struct pc_arch_files *files) {
    pc_list_free(&files->archs);
    pc_list_free(&files->paths);
}

int pc_copy_file(const char *from, const char *to) {
    char *data = NULL;
    size_t len = 0;
    int status = pc_read_file(from, &data, &len);
    if (!status) {
        status = pc_write_file(to, data, len);
    }
    free(data);
    return status;
}
