/*
 * Where CPython finds an extension module's file, and how a wheel holding one
 * is tagged. Both follow from the interpreter's version. Linux x86_64 only.
 *
 * A version here is its major and minor numbers together, as both names write
 * it: 313 for CPython 3.13.
 */
#include "please_cuda.h"

#include <stdlib.h>
#include <string.h>

#define EXT_SUFFIX_START ".cpython-"
#define EXT_SUFFIX_END "-x86_64-linux-gnu.so"
#define DIGITS "0123456789"

int pc_python_version(const char *include, char **version) {
    char *path = pc_format("%s/patchlevel.h", include);
    char *text = NULL;
    size_t len = 0;
    int status = pc_read_file(path, &text, &len);
    if (!status) {
        char *major = pc_defined_digits(text, "PY_MAJOR_VERSION");
        char *minor = pc_defined_digits(text, "PY_MINOR_VERSION");
        if (major && minor) {
            *version = pc_format("%s%s", major, minor);
        } else {
            status = pc_fail(PC_FAILED, "%s defines no %s", path, major ? "PY_MINOR_VERSION" : "PY_MAJOR_VERSION");
        }
        free(minor);
        free(major);
    }
    free(text);
    free(path);
    return status;
}

char *pc_python_extension_file(const char *module, const char *version) {
    char *file = pc_format("%s" EXT_SUFFIX_START "%s" EXT_SUFFIX_END, module, version);
    /* Each package the module is in is a directory. */
    for (size_t i = 0; module[i]; i++) {
        if (file[i] == '.') {
            file[i] = '/';
        }
    }
    return file;
}

int pc_python_parse_extension_file(const char *file, char **module, char **version) {
    const char *slash = strrchr(file, '/');
    const char *name = slash ? slash + 1 : file;
    const char *start = strstr(name, EXT_SUFFIX_START);
    if (start && start > name) {
        const char *digits = start + strlen(EXT_SUFFIX_START);
        size_t digits_len = strspn(digits, DIGITS);
        if (digits_len > 0 && strcmp(digits + digits_len, EXT_SUFFIX_END) == 0) {
            *module = pc_format("%.*s", (int)(start - file), file);
            for (char *c = *module; *c; c++) {
                if (*c == '/') {
                    *c = '.';
                }
            }
            *version = pc_format("%.*s", (int)digits_len, digits);
            return 0;
        }
    }
    return pc_fail(PC_FAILED, "%s is not named as an extension module: <module>" EXT_SUFFIX_START
                              "<version>" EXT_SUFFIX_END, file);
}

char *pc_python_wheel_tag(const char *version) {
    if (!version) {
        return pc_strdup("py3-none-any");
    }
    return pc_format("cp%s-cp%s-linux_x86_64", version, version);
}
