/*
 * please_cuda manifest: turns NVIDIA's redistrib_<version>.json into the
 * plugin's pinned manifest, toolkit/redist/<version>.build_defs: each
 * component's version, URL and sha256, for linux-x86_64 only.
 */
#include "please_cuda.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define REDIST_URL "https://developer.download.nvidia.com/compute/cuda/redist/"
#define PLATFORM "linux-x86_64"

/* A growing text buffer. */
struct text {
    char *data;
    size_t len;
    size_t cap;
};

static void put(struct text *t, const char *s) {
    size_t len = strlen(s);
    if (t->len + len + 1 > t->cap) {
        while (t->len + len + 1 > t->cap) {
            t->cap = t->cap ? t->cap * 2 : 4096;
        }
        t->data = pc_realloc(t->data, t->cap);
    }
    memcpy(t->data + t->len, s, len + 1);
    t->len += len;
}

/* The manifest quotes every value, so a value may hold only printable ASCII
 * without a quote or a backslash. */
static int is_plain(const struct pc_json *value) {
    for (size_t i = 0; i < value->length; i++) {
        unsigned char c = (unsigned char)value->text[i];
        if (c < 0x20 || c > 0x7e || c == '"' || c == '\\') {
            return 0;
        }
    }
    return 1;
}

/* The string member name of object, checked plain. */
static int get_string(const char *what, const char *component, const struct pc_json *object, const char *name,
                      const char **value) {
    const struct pc_json *member = pc_json_get(object, name);
    if (!member || member->type != PC_JSON_STRING) {
        return pc_fail(PC_FAILED, "%s: %s has no string %s", what, component, name);
    }
    if (!is_plain(member)) {
        return pc_fail(PC_FAILED, "%s: %s's %s holds a character a manifest cannot quote", what, component, name);
    }
    *value = member->text;
    return 0;
}

static int is_sha256(const char *s) {
    size_t len = strlen(s);
    if (len != 64) {
        return 0;
    }
    for (size_t i = 0; i < len; i++) {
        if (!((s[i] >= '0' && s[i] <= '9') || (s[i] >= 'a' && s[i] <= 'f'))) {
            return 0;
        }
    }
    return 1;
}

static int compare_members(const void *a, const void *b) {
    const struct pc_json_member *x = *(const struct pc_json_member *const *)a;
    const struct pc_json_member *y = *(const struct pc_json_member *const *)b;
    return strcmp(x->name, y->name);
}

/* Whether a component is pinned: its linux-x86_64 entry holds one archive.
 * One with no entry, or whose entry holds variants (cuda_compat's
 * cuda13.2), is not. */
static int is_pinned(const char *what, const struct pc_json_member *component, int *pinned) {
    *pinned = 0;
    const struct pc_json *platform = pc_json_get(&component->value, PLATFORM);
    if (!platform) {
        return 0;
    }
    if (platform->type != PC_JSON_OBJECT) {
        return pc_fail(PC_FAILED, "%s: %s's " PLATFORM " is not an object", what, component->name);
    }
    if (pc_json_get(platform, "relative_path")) {
        *pinned = 1;
        return 0;
    }
    for (size_t i = 0; i < platform->count; i++) {
        if (platform->members[i].value.type != PC_JSON_OBJECT) {
            return pc_fail(PC_FAILED, "%s: %s's " PLATFORM " has no relative_path and is not a set of variants",
                           what, component->name);
        }
    }
    return 0;
}

static int put_component(const char *what, const struct pc_json_member *component, struct text *out) {
    const struct pc_json *platform = pc_json_get(&component->value, PLATFORM);
    const char *version;
    const char *relative_path;
    const char *sha256;
    int status = get_string(what, component->name, &component->value, "version", &version);
    if (!status) {
        status = get_string(what, component->name, platform, "relative_path", &relative_path);
    }
    if (!status && !pc_json_get(platform, "sha256")) {
        status = pc_fail(PC_FAILED, "%s: %s has a relative_path and no sha256", what, component->name);
    }
    if (!status) {
        status = get_string(what, component->name, platform, "sha256", &sha256);
    }
    if (!status && !is_sha256(sha256)) {
        status = pc_fail(PC_FAILED, "%s: %s's sha256 \"%s\" is not 64 lowercase hex digits", what, component->name,
                         sha256);
    }
    if (status) {
        return status;
    }
    char *entry = pc_format("        \"%s\": {\n"
                            "            \"version\": \"%s\",\n"
                            "            \"url\": \"" REDIST_URL "%s\",\n"
                            "            \"sha256\": \"%s\",\n"
                            "        },\n",
                            component->name, version, relative_path, sha256);
    put(out, entry);
    free(entry);
    return 0;
}

int pc_manifest_text(const char *what, const struct pc_json *redist, char **text) {
    if (redist->type != PC_JSON_OBJECT) {
        return pc_fail(PC_FAILED, "%s is not a JSON object", what);
    }
    const char *label;
    const char *date;
    int status = get_string(what, "the manifest", redist, "release_label", &label);
    if (!status) {
        status = get_string(what, "the manifest", redist, "release_date", &date);
    }
    if (status) {
        return status;
    }
    /* The components, sorted by name; members that are not objects are the
     * manifest's own fields (release_label and the like). */
    const struct pc_json_member **components = pc_alloc(redist->count * sizeof *components);
    size_t count = 0;
    for (size_t i = 0; i < redist->count && !status; i++) {
        const struct pc_json_member *member = &redist->members[i];
        if (member->value.type != PC_JSON_OBJECT) {
            continue;
        }
        if (strlen(member->name) != member->name_length) {
            status = pc_fail(PC_FAILED, "%s: a component name holds a NUL", what);
            break;
        }
        int pinned = 0;
        status = is_pinned(what, member, &pinned);
        if (!status && pinned) {
            components[count++] = member;
        }
    }
    if (!status && count > 1) {
        qsort(components, count, sizeof *components, compare_members);
    }
    struct text out = {0};
    if (!status) {
        char *head = pc_format("# Generated by please_cuda manifest from NVIDIA's redistrib_%s.json; do not edit.\n"
                               "CUDA_REDIST = {\n"
                               "    \"version\": \"%s\",\n"
                               "    \"release_date\": \"%s\",\n"
                               "    \"components\": {\n",
                               label, label, date);
        put(&out, head);
        free(head);
    }
    for (size_t i = 0; i < count && !status; i++) {
        struct pc_json name = {.type = PC_JSON_STRING, .text = components[i]->name,
                               .length = components[i]->name_length};
        if (!is_plain(&name)) {
            status = pc_fail(PC_FAILED, "%s: the component name %s holds a character a manifest cannot quote", what,
                             components[i]->name);
        } else {
            status = put_component(what, components[i], &out);
        }
    }
    if (!status) {
        put(&out, "    },\n}\n");
        *text = out.data;
    } else {
        free(out.data);
    }
    free(components);
    return status;
}

int pc_manifest(int argc, char **argv) {
    const char *json = NULL;
    const char *out = NULL;
    for (int i = 0; i < argc; i += 2) {
        if (i + 1 >= argc) {
            return pc_fail(PC_USAGE, "manifest: %s needs a value", argv[i]);
        }
        if (strcmp(argv[i], "--json") == 0) {
            json = argv[i + 1];
        } else if (strcmp(argv[i], "--out") == 0) {
            out = argv[i + 1];
        } else {
            return pc_fail(PC_USAGE, "manifest: unknown flag %s", argv[i]);
        }
    }
    if (!json || !out) {
        return pc_fail(PC_USAGE, "manifest needs --json and --out");
    }
    char *input = NULL;
    size_t len = 0;
    struct pc_json redist = {0};
    char *text = NULL;
    int status = pc_read_file(json, &input, &len);
    if (!status) {
        status = pc_json_parse(json, input, len, &redist);
    }
    if (!status) {
        status = pc_manifest_text(json, &redist, &text);
    }
    if (!status) {
        FILE *file = fopen(out, "w");
        if (!file) {
            status = pc_fail(PC_FAILED, "cannot write %s: %s", out, strerror(errno));
        } else {
            size_t text_len = strlen(text);
            int failed = fwrite(text, 1, text_len, file) != text_len;
            failed = fclose(file) != 0 || failed;
            if (failed) {
                status = pc_fail(PC_FAILED, "cannot write %s: %s", out, strerror(errno));
            }
        }
    }
    free(text);
    pc_json_free(&redist);
    free(input);
    return status;
}
