/*
 * An RFC 8259 JSON parser, enough for NVIDIA's redistrib_<version>.json: every
 * value type, string escapes with surrogate pairs, UTF-8 checked. A member
 * name an object repeats is refused, since which value it means is undefined.
 */
#include "please_cuda.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Deeper nesting than this is refused rather than recursed into. */
#define MAX_DEPTH 512

struct parser {
    const char *what;
    const unsigned char *text;
    size_t length;
    size_t at;
};

static int fault(const struct parser *p, const char *reason) {
    return pc_fail(PC_FAILED, "%s: %s at byte %zu", p->what, reason, p->at);
}

static void skip_space(struct parser *p) {
    while (p->at < p->length) {
        unsigned char c = p->text[p->at];
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
            return;
        }
        p->at++;
    }
}

/* A growing byte buffer for a decoded string. */
struct bytes {
    char *data;
    size_t len;
    size_t cap;
};

static void put_byte(struct bytes *b, unsigned char c) {
    if (b->len + 2 > b->cap) {
        b->cap = b->cap ? b->cap * 2 : 32;
        b->data = pc_realloc(b->data, b->cap);
    }
    b->data[b->len++] = (char)c;
    b->data[b->len] = '\0';
}

static void put_code_point(struct bytes *b, uint32_t c) {
    if (c < 0x80) {
        put_byte(b, (unsigned char)c);
    } else if (c < 0x800) {
        put_byte(b, (unsigned char)(0xc0 | c >> 6));
        put_byte(b, (unsigned char)(0x80 | (c & 0x3f)));
    } else if (c < 0x10000) {
        put_byte(b, (unsigned char)(0xe0 | c >> 12));
        put_byte(b, (unsigned char)(0x80 | (c >> 6 & 0x3f)));
        put_byte(b, (unsigned char)(0x80 | (c & 0x3f)));
    } else {
        put_byte(b, (unsigned char)(0xf0 | c >> 18));
        put_byte(b, (unsigned char)(0x80 | (c >> 12 & 0x3f)));
        put_byte(b, (unsigned char)(0x80 | (c >> 6 & 0x3f)));
        put_byte(b, (unsigned char)(0x80 | (c & 0x3f)));
    }
}

/* Reads the 4 hex digits of a \u escape at p->at. */
static int read_hex4(struct parser *p, uint32_t *value) {
    if (p->length - p->at < 4) {
        return fault(p, "a \\u escape is cut short");
    }
    *value = 0;
    for (int i = 0; i < 4; i++) {
        unsigned char c = p->text[p->at];
        uint32_t digit;
        if (c >= '0' && c <= '9') {
            digit = c - '0';
        } else if (c >= 'a' && c <= 'f') {
            digit = c - 'a' + 10;
        } else if (c >= 'A' && c <= 'F') {
            digit = c - 'A' + 10;
        } else {
            return fault(p, "a \\u escape needs 4 hex digits");
        }
        *value = *value << 4 | digit;
        p->at++;
    }
    return 0;
}

/* Checks the UTF-8 sequence starting at p->at and copies it. */
static int copy_utf8(struct parser *p, struct bytes *out) {
    unsigned char c = p->text[p->at];
    size_t extra;
    uint32_t min;
    uint32_t code;
    if (c >= 0xc2 && c <= 0xdf) {
        extra = 1, min = 0x80, code = c & 0x1f;
    } else if (c >= 0xe0 && c <= 0xef) {
        extra = 2, min = 0x800, code = c & 0x0f;
    } else if (c >= 0xf0 && c <= 0xf4) {
        extra = 3, min = 0x10000, code = c & 0x07;
    } else {
        return fault(p, "invalid UTF-8");
    }
    if (p->length - p->at <= extra) {
        return fault(p, "invalid UTF-8");
    }
    for (size_t i = 1; i <= extra; i++) {
        unsigned char next = p->text[p->at + i];
        if ((next & 0xc0) != 0x80) {
            return fault(p, "invalid UTF-8");
        }
        code = code << 6 | (next & 0x3f);
    }
    if (code < min || code > 0x10ffff || (code >= 0xd800 && code <= 0xdfff)) {
        return fault(p, "invalid UTF-8");
    }
    for (size_t i = 0; i <= extra; i++) {
        put_byte(out, p->text[p->at++]);
    }
    return 0;
}

static int parse_escape(struct parser *p, struct bytes *out) {
    if (p->at >= p->length) {
        return fault(p, "the text ends inside a string");
    }
    unsigned char c = p->text[p->at];
    const char *simple = "\"\\/bfnrt";
    const char *meaning = "\"\\/\b\f\n\r\t";
    const char *found = c ? strchr(simple, c) : NULL;
    if (found) {
        put_byte(out, (unsigned char)meaning[found - simple]);
        p->at++;
        return 0;
    }
    if (c != 'u') {
        return fault(p, "an unknown escape");
    }
    p->at++;
    uint32_t code;
    int status = read_hex4(p, &code);
    if (status) {
        return status;
    }
    if (code >= 0xdc00 && code <= 0xdfff) {
        return fault(p, "a low surrogate with no high surrogate before it");
    }
    if (code >= 0xd800 && code <= 0xdbff) {
        if (p->length - p->at < 2 || p->text[p->at] != '\\' || p->text[p->at + 1] != 'u') {
            return fault(p, "a high surrogate with no low surrogate after it");
        }
        p->at += 2;
        uint32_t low;
        status = read_hex4(p, &low);
        if (status) {
            return status;
        }
        if (low < 0xdc00 || low > 0xdfff) {
            return fault(p, "a high surrogate with no low surrogate after it");
        }
        code = 0x10000 + ((code - 0xd800) << 10) + (low - 0xdc00);
    }
    put_code_point(out, code);
    return 0;
}

/* Parses the string starting at the quote at p->at. */
static int parse_string(struct parser *p, char **text, size_t *length) {
    struct bytes out = {0};
    put_byte(&out, 0);
    out.len = 0;
    p->at++;
    for (;;) {
        if (p->at >= p->length) {
            free(out.data);
            return fault(p, "the text ends inside a string");
        }
        unsigned char c = p->text[p->at];
        int status = 0;
        if (c == '"') {
            p->at++;
            break;
        } else if (c == '\\') {
            p->at++;
            status = parse_escape(p, &out);
        } else if (c < 0x20) {
            status = fault(p, "a control character in a string");
        } else if (c < 0x80) {
            put_byte(&out, c);
            p->at++;
        } else {
            status = copy_utf8(p, &out);
        }
        if (status) {
            free(out.data);
            return status;
        }
    }
    *text = out.data;
    *length = out.len;
    return 0;
}

static int parse_number(struct parser *p, struct pc_json *value) {
    size_t start = p->at;
    const unsigned char *t = p->text;
    size_t n = p->length;
    if (p->at < n && t[p->at] == '-') {
        p->at++;
    }
    if (p->at < n && t[p->at] == '0') {
        p->at++;
    } else if (p->at < n && t[p->at] >= '1' && t[p->at] <= '9') {
        while (p->at < n && t[p->at] >= '0' && t[p->at] <= '9') {
            p->at++;
        }
    } else {
        return fault(p, "a number needs a digit");
    }
    if (p->at < n && t[p->at] == '.') {
        p->at++;
        if (p->at >= n || t[p->at] < '0' || t[p->at] > '9') {
            return fault(p, "a number's fraction needs a digit");
        }
        while (p->at < n && t[p->at] >= '0' && t[p->at] <= '9') {
            p->at++;
        }
    }
    if (p->at < n && (t[p->at] == 'e' || t[p->at] == 'E')) {
        p->at++;
        if (p->at < n && (t[p->at] == '+' || t[p->at] == '-')) {
            p->at++;
        }
        if (p->at >= n || t[p->at] < '0' || t[p->at] > '9') {
            return fault(p, "a number's exponent needs a digit");
        }
        while (p->at < n && t[p->at] >= '0' && t[p->at] <= '9') {
            p->at++;
        }
    }
    value->type = PC_JSON_NUMBER;
    value->length = p->at - start;
    value->text = pc_format("%.*s", (int)value->length, (const char *)t + start);
    return 0;
}

static int parse_literal(struct parser *p, const char *word, enum pc_json_type type, struct pc_json *value) {
    size_t len = strlen(word);
    if (p->length - p->at < len || memcmp(p->text + p->at, word, len) != 0) {
        return fault(p, "an unexpected character");
    }
    p->at += len;
    value->type = type;
    return 0;
}

static int parse_value(struct parser *p, struct pc_json *value, int depth);

static int parse_array(struct parser *p, struct pc_json *value, int depth) {
    value->type = PC_JSON_ARRAY;
    p->at++;
    skip_space(p);
    if (p->at < p->length && p->text[p->at] == ']') {
        p->at++;
        return 0;
    }
    size_t cap = 0;
    for (;;) {
        if (value->count == cap) {
            cap = cap ? cap * 2 : 8;
            value->elements = pc_realloc(value->elements, cap * sizeof *value->elements);
        }
        struct pc_json *element = &value->elements[value->count];
        memset(element, 0, sizeof *element);
        value->count++;
        int status = parse_value(p, element, depth + 1);
        if (status) {
            return status;
        }
        skip_space(p);
        if (p->at >= p->length) {
            return fault(p, "the text ends inside an array");
        }
        if (p->text[p->at] == ']') {
            p->at++;
            return 0;
        }
        if (p->text[p->at] != ',') {
            return fault(p, "expected ',' or ']'");
        }
        p->at++;
    }
}

static int parse_object(struct parser *p, struct pc_json *value, int depth) {
    value->type = PC_JSON_OBJECT;
    p->at++;
    skip_space(p);
    if (p->at < p->length && p->text[p->at] == '}') {
        p->at++;
        return 0;
    }
    size_t cap = 0;
    for (;;) {
        skip_space(p);
        if (p->at >= p->length || p->text[p->at] != '"') {
            return fault(p, "expected a member name");
        }
        size_t name_at = p->at;
        char *name;
        size_t name_length;
        int status = parse_string(p, &name, &name_length);
        if (status) {
            return status;
        }
        for (size_t i = 0; i < value->count; i++) {
            if (value->members[i].name_length == name_length &&
                memcmp(value->members[i].name, name, name_length) == 0) {
                free(name);
                p->at = name_at;
                return fault(p, "a member name the object already has");
            }
        }
        if (value->count == cap) {
            cap = cap ? cap * 2 : 8;
            value->members = pc_realloc(value->members, cap * sizeof *value->members);
        }
        struct pc_json_member *member = &value->members[value->count];
        memset(member, 0, sizeof *member);
        member->name = name;
        member->name_length = name_length;
        value->count++;
        skip_space(p);
        if (p->at >= p->length || p->text[p->at] != ':') {
            return fault(p, "expected ':'");
        }
        p->at++;
        status = parse_value(p, &member->value, depth + 1);
        if (status) {
            return status;
        }
        skip_space(p);
        if (p->at >= p->length) {
            return fault(p, "the text ends inside an object");
        }
        if (p->text[p->at] == '}') {
            p->at++;
            return 0;
        }
        if (p->text[p->at] != ',') {
            return fault(p, "expected ',' or '}'");
        }
        p->at++;
    }
}

static int parse_value(struct parser *p, struct pc_json *value, int depth) {
    if (depth > MAX_DEPTH) {
        return fault(p, "nesting deeper than 512");
    }
    skip_space(p);
    if (p->at >= p->length) {
        return fault(p, "the text ends where a value was expected");
    }
    switch (p->text[p->at]) {
    case '{':
        return parse_object(p, value, depth);
    case '[':
        return parse_array(p, value, depth);
    case '"':
        value->type = PC_JSON_STRING;
        return parse_string(p, &value->text, &value->length);
    case 't':
        return parse_literal(p, "true", PC_JSON_TRUE, value);
    case 'f':
        return parse_literal(p, "false", PC_JSON_FALSE, value);
    case 'n':
        return parse_literal(p, "null", PC_JSON_NULL, value);
    default:
        if (p->text[p->at] == '-' || (p->text[p->at] >= '0' && p->text[p->at] <= '9')) {
            return parse_number(p, value);
        }
        return fault(p, "an unexpected character");
    }
}

int pc_json_parse(const char *what, const char *text, size_t length, struct pc_json *value) {
    struct parser p = {.what = what, .text = (const unsigned char *)text, .length = length, .at = 0};
    memset(value, 0, sizeof *value);
    int status = parse_value(&p, value, 0);
    if (!status) {
        skip_space(&p);
        if (p.at < p.length) {
            status = fault(&p, "more text after the value");
        }
    }
    if (status) {
        pc_json_free(value);
    }
    return status;
}

void pc_json_free(struct pc_json *value) {
    free(value->text);
    for (size_t i = 0; value->elements && i < value->count; i++) {
        pc_json_free(&value->elements[i]);
    }
    for (size_t i = 0; value->members && i < value->count; i++) {
        free(value->members[i].name);
        pc_json_free(&value->members[i].value);
    }
    free(value->elements);
    free(value->members);
    memset(value, 0, sizeof *value);
}

const struct pc_json *pc_json_get(const struct pc_json *object, const char *name) {
    if (object->type != PC_JSON_OBJECT) {
        return NULL;
    }
    size_t len = strlen(name);
    for (size_t i = 0; i < object->count; i++) {
        if (object->members[i].name_length == len && memcmp(object->members[i].name, name, len) == 0) {
            return &object->members[i].value;
        }
    }
    return NULL;
}
