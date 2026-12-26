/*
 * The JSON parser, and the manifest please_cuda writes from a small fixture
 * redistrib JSON.
 */
#include "test_support.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void test_values(void) {
    const char text[] = " {\"s\": \"q\\\"b\\\\s\\/b\\bf\\fn\\nr\\rt\\t\\u00e9\\ud83d\\ude00\", "
                        "\"n\": [0, -1.5e10, 2E+3, true, false, null, {}, []], \"deep\": [[[[\"x\"]]]]}\n";
    struct pc_json value;
    CHECK(pc_json_parse("text", text, sizeof text - 1, &value) == 0);
    CHECK(value.type == PC_JSON_OBJECT && value.count == 3);
    CHECK_STRING(value.members[0].name, "s");

    const struct pc_json *s = pc_json_get(&value, "s");
    CHECK(s && s->type == PC_JSON_STRING);
    CHECK_STRING(s->text, "q\"b\\s/b\bf\fn\nr\rt\t\xc3\xa9\xf0\x9f\x98\x80");
    CHECK(s->length == strlen(s->text));

    const struct pc_json *n = pc_json_get(&value, "n");
    CHECK(n && n->type == PC_JSON_ARRAY && n->count == 8);
    CHECK(n->elements[0].type == PC_JSON_NUMBER);
    CHECK_STRING(n->elements[0].text, "0");
    CHECK_STRING(n->elements[1].text, "-1.5e10");
    CHECK_STRING(n->elements[2].text, "2E+3");
    CHECK(n->elements[3].type == PC_JSON_TRUE);
    CHECK(n->elements[4].type == PC_JSON_FALSE);
    CHECK(n->elements[5].type == PC_JSON_NULL);
    CHECK(n->elements[6].type == PC_JSON_OBJECT && n->elements[6].count == 0);
    CHECK(n->elements[7].type == PC_JSON_ARRAY && n->elements[7].count == 0);

    const struct pc_json *deep = pc_json_get(&value, "deep");
    for (int i = 0; i < 4; i++) {
        CHECK(deep->type == PC_JSON_ARRAY && deep->count == 1);
        deep = &deep->elements[0];
    }
    CHECK_STRING(deep->text, "x");
    CHECK(pc_json_get(&value, "missing") == NULL);
    CHECK(pc_json_get(s, "s") == NULL);
    pc_json_free(&value);

    /* A NUL inside a string is kept. */
    const char nul[] = "\"a\\u0000b\"";
    CHECK(pc_json_parse("nul", nul, sizeof nul - 1, &value) == 0);
    CHECK(value.length == 3 && memcmp(value.text, "a\0b", 3) == 0);
    pc_json_free(&value);
}

static void test_malformed(void) {
    const struct {
        const char *text;
        const char *message;
    } cases[] = {
        {.text = "", .message = "bad: the text ends where a value was expected at byte 0"},
        {.text = "{\"a\": }", .message = "bad: an unexpected character at byte 6"},
        {.text = "[1,]", .message = "bad: an unexpected character at byte 3"},
        {.text = "[1 2]", .message = "bad: expected ',' or ']' at byte 3"},
        {.text = "{\"a\" 1}", .message = "bad: expected ':' at byte 5"},
        {.text = "{1: 2}", .message = "bad: expected a member name at byte 1"},
        {.text = "{\"a\": 1,}", .message = "bad: expected a member name at byte 8"},
        {.text = "{\"a\": 1, \"a\": 2}", .message = "bad: a member name the object already has at byte 9"},
        {.text = "\"abc", .message = "bad: the text ends inside a string at byte 4"},
        {.text = "\"a\x01\"", .message = "bad: a control character in a string at byte 2"},
        {.text = "\"\\x\"", .message = "bad: an unknown escape at byte 2"},
        {.text = "\"\\u12g4\"", .message = "bad: a \\u escape needs 4 hex digits at byte 5"},
        {.text = "\"\\ud800\"", .message = "bad: a high surrogate with no low surrogate after it at byte 7"},
        {.text = "\"\\ud800\\u0041\"", .message = "bad: a high surrogate with no low surrogate after it at byte 13"},
        {.text = "\"\\udc00\"", .message = "bad: a low surrogate with no high surrogate before it at byte 7"},
        {.text = "\"\xff\"", .message = "bad: invalid UTF-8 at byte 1"},
        {.text = "\"\xc3\"", .message = "bad: invalid UTF-8 at byte 1"},
        {.text = "\"\xc0\xaf\"", .message = "bad: invalid UTF-8 at byte 1"},
        {.text = "\"\xed\xa0\x80\"", .message = "bad: invalid UTF-8 at byte 1"},
        {.text = "01", .message = "bad: more text after the value at byte 1"},
        {.text = "-", .message = "bad: a number needs a digit at byte 1"},
        {.text = "1.", .message = "bad: a number's fraction needs a digit at byte 2"},
        {.text = "1e", .message = "bad: a number's exponent needs a digit at byte 2"},
        {.text = "tru", .message = "bad: an unexpected character at byte 0"},
        {.text = "{} x", .message = "bad: more text after the value at byte 3"},
        {.text = "[", .message = "bad: the text ends where a value was expected at byte 1"},
        {.text = "[1", .message = "bad: the text ends inside an array at byte 2"},
        {.text = "{\"a\": 1", .message = "bad: the text ends inside an object at byte 7"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        struct pc_json value;
        if (pc_json_parse("bad", cases[i].text, strlen(cases[i].text), &value) != PC_FAILED) {
            fprintf(stderr, "case %zu: %s parsed\n", i, cases[i].text);
            exit(1);
        }
        CHECK_STRING(pc_error, cases[i].message);
        CHECK(value.type == PC_JSON_NULL && value.text == NULL && value.members == NULL);
    }

    /* Nesting deeper than 512 is refused, not recursed into. */
    char deep[1200];
    memset(deep, '[', 600);
    memset(deep + 600, ']', 600);
    struct pc_json value;
    CHECK(pc_json_parse("deep", deep, sizeof deep, &value) == PC_FAILED);
    CHECK_STRING(pc_error, "deep: nesting deeper than 512 at byte 513");
}

static const char WANT[] =
    "# Generated by please_cuda manifest from NVIDIA's redistrib_1.2.3.json; do not edit.\n"
    "CUDA_REDIST = {\n"
    "    \"version\": \"1.2.3\",\n"
    "    \"release_date\": \"2026-01-02\",\n"
    "    \"components\": {\n"
    "        \"cuda_alpha\": {\n"
    "            \"version\": \"1.2.7\",\n"
    "            \"url\": \"https://developer.download.nvidia.com/compute/cuda/redist/"
    "cuda_alpha/linux-x86_64/cuda_alpha-linux-x86_64-1.2.7-archive.tar.xz\",\n"
    "            \"sha256\": \"1111111111111111111111111111111111111111111111111111111111111111\",\n"
    "        },\n"
    "        \"cuda_zeta\": {\n"
    "            \"version\": \"1.2.9\",\n"
    "            \"url\": \"https://developer.download.nvidia.com/compute/cuda/redist/"
    "cuda_zeta/linux-x86_64/cuda_zeta-linux-x86_64-1.2.9-archive.tar.xz\",\n"
    "            \"sha256\": \"2222222222222222222222222222222222222222222222222222222222222222\",\n"
    "        },\n"
    "    },\n"
    "}\n";

static void test_manifest(const char *dir) {
    /* Sorted by name; cuda_compat (nested variants) and cuda_mac_only (no
     * linux-x86_64) are left out. */
    char *out = pc_format("%s/1.2.3.build_defs", dir);
    char *json = test_data("FIXTURE_JSON");
    const char *argv[] = {"--json", json, "--out", out, NULL};
    CHECK(pc_manifest(4, (char **)argv) == 0);
    char *text = test_read(out, NULL);
    CHECK_STRING(text, WANT);
    free(text);

    const char *usage[] = {"--json", json, NULL};
    CHECK(pc_manifest(2, (char **)usage) == PC_USAGE);
    CHECK_STRING(pc_error, "manifest needs --json and --out");
    free(json);
    free(out);
}

static void test_manifest_refused(void) {
    const struct {
        const char *json;
        const char *message;
    } cases[] = {
        {.json = "[]", .message = "bad is not a JSON object"},
        {.json = "{\"release_date\": \"d\"}", .message = "bad: the manifest has no string release_label"},
        {.json = "{\"release_label\": \"1\", \"release_date\": \"d\", "
                 "\"a\": {\"version\": \"1\", \"linux-x86_64\": {\"relative_path\": \"p\"}}}",
         .message = "bad: a has a relative_path and no sha256"},
        {.json = "{\"release_label\": \"1\", \"release_date\": \"d\", "
                 "\"a\": {\"version\": \"1\", \"linux-x86_64\": {\"relative_path\": \"p\", \"sha256\": \"AB\"}}}",
         .message = "bad: a's sha256 \"AB\" is not 64 lowercase hex digits"},
        {.json = "{\"release_label\": \"1\", \"release_date\": \"d\", "
                 "\"a\": {\"version\": \"1\\\"\", \"linux-x86_64\": {\"relative_path\": \"p\", \"sha256\": \"x\"}}}",
         .message = "bad: a's version holds a character a manifest cannot quote"},
        {.json = "{\"release_label\": \"1\", \"release_date\": \"d\", "
                 "\"a\": {\"version\": \"1\", \"linux-x86_64\": [1]}}",
         .message = "bad: a's linux-x86_64 is not an object"},
        {.json = "{\"release_label\": \"1\", \"release_date\": \"d\", "
                 "\"a\": {\"version\": \"1\", \"linux-x86_64\": {\"sha256\": \"x\"}}}",
         .message = "bad: a's linux-x86_64 has no relative_path and is not a set of variants"},
    };
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
        struct pc_json redist;
        CHECK(pc_json_parse("bad", cases[i].json, strlen(cases[i].json), &redist) == 0);
        char *text = NULL;
        if (pc_manifest_text("bad", &redist, &text) != PC_FAILED) {
            fprintf(stderr, "case %zu: %s gave a manifest\n", i, cases[i].json);
            exit(1);
        }
        CHECK_STRING(pc_error, cases[i].message);
        CHECK(text == NULL);
        pc_json_free(&redist);
    }
}

int main(void) {
    test_start("manifest_test");
    test_values();
    test_malformed();
    char *dir = test_scratch();
    test_manifest(dir);
    test_manifest_refused();
    free(dir);
    test_passed();
    return 0;
}
