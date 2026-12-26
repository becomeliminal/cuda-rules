/*
 * Makes nvcc's objects the same bytes on every build, and reads which symbols
 * a shared object defines.
 *
 * nvcc compiles a .cu file's host half from a temporary file named
 * tmpxft_<8 hex digits: its process id>_<8 hex digits>-<n>_<stem>.cudafe1.cpp,
 * and the host compiler records that name as the object's STT_FILE symbol.
 * When the file has a dynamic initialiser, the host compiler also names the
 * function that runs its initialisers after the file:
 * _GLOBAL__sub_I_tmpxft_<the same digits>_<8 hex digits>_<n>_<stem>.cudafe1.cpp
 * (_GLOBAL__sub_D_ for destructors). So two compiles of the same input differ
 * in those digits. Each is overwritten with 0, in place: the same length, and
 * no other byte changes.
 *
 * The ELF64 structures are read field by field, little-endian, so this needs
 * no <elf.h>.
 */
#include "please_cuda.h"

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define ELF_HEADER_SIZE 64
#define SECTION_HEADER_SIZE 64
#define SYMBOL_SIZE 24
#define SHT_SYMTAB 2
#define SHT_DYNSYM 11
#define SHN_UNDEF 0
#define STT_FILE 4

#define TMPXFT_PREFIX "tmpxft_"
#define TMPXFT_PREFIX_LEN 7
/* The host compiler's name for a file's initialisers, before the letter (I or
 * D) and the underscore that follow it. */
#define SUB_PREFIX "_GLOBAL__sub_"
#define SUB_PREFIX_LEN 13
#define PID_DIGITS 8

static uint16_t le16(const unsigned char *p) {
    return (uint16_t)(p[0] | p[1] << 8);
}

static uint32_t le32(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t le64(const unsigned char *p) {
    return (uint64_t)le32(p) | (uint64_t)le32(p + 4) << 32;
}

/* Whether [offset, offset + len) lies within size bytes. */
static int within(uint64_t offset, uint64_t len, size_t size) {
    return offset <= size && len <= size - offset;
}

static int is_hex(unsigned char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

/* Where nvcc's process id starts in the symbol name at names + name, or
 * NULL when the name holds none: tmpxft_ (an STT_FILE symbol's) or
 * _GLOBAL__sub_I_tmpxft_ or _GLOBAL__sub_D_tmpxft_ (any symbol's), then 8 hex
 * digits and an underscore. */
static unsigned char *pid_digits(unsigned char *names, uint64_t name, uint64_t names_size, int is_file) {
    if (!is_file) {
        if (!within(name, SUB_PREFIX_LEN + 2, names_size) || memcmp(names + name, SUB_PREFIX, SUB_PREFIX_LEN) != 0 ||
            (names[name + SUB_PREFIX_LEN] != 'I' && names[name + SUB_PREFIX_LEN] != 'D') ||
            names[name + SUB_PREFIX_LEN + 1] != '_') {
            return NULL;
        }
        name += SUB_PREFIX_LEN + 2;
    }
    if (!within(name, TMPXFT_PREFIX_LEN + PID_DIGITS + 1, names_size) ||
        memcmp(names + name, TMPXFT_PREFIX, TMPXFT_PREFIX_LEN) != 0 ||
        names[name + TMPXFT_PREFIX_LEN + PID_DIGITS] != '_') {
        return NULL;
    }
    unsigned char *digits = names + name + TMPXFT_PREFIX_LEN;
    for (int d = 0; d < PID_DIGITS; d++) {
        if (!is_hex(digits[d])) {
            return NULL;
        }
    }
    return digits;
}

/* A section header's fields. */
struct section {
    uint32_t type;
    uint64_t offset;
    uint64_t size;
    uint32_t link;
    uint64_t entsize;
};

static struct section section_at(const unsigned char *header) {
    struct section section = {
        .type = le32(header + 4),
        .offset = le64(header + 0x18),
        .size = le64(header + 0x20),
        .link = le32(header + 0x28),
        .entsize = le64(header + 0x38),
    };
    return section;
}

/* A symbol table, and the strings its symbols' names are offsets into. */
struct symbols {
    struct section table;
    struct section names;
};

/* Finds the symbol table of an ELF64 little-endian file held in memory: its
 * section of the given type, which name names in messages. */
static int find_symbols(const char *what, const unsigned char *bytes, size_t size, uint32_t type, const char *name,
                        struct symbols *symbols) {
    if (size < ELF_HEADER_SIZE || memcmp(bytes, "\177ELF", 4) != 0 || bytes[4] != 2 || bytes[5] != 1) {
        return pc_fail(PC_FAILED, "%s is not a little-endian ELF64 file", what);
    }
    uint64_t shoff = le64(bytes + 0x28);
    uint16_t shentsize = le16(bytes + 0x3a);
    uint64_t shnum = le16(bytes + 0x3c);
    if (shoff == 0) {
        return pc_fail(PC_FAILED, "%s has no %s", what, name);
    }
    if (shentsize < SECTION_HEADER_SIZE || !within(shoff, shentsize, size)) {
        return pc_fail(PC_FAILED, "%s: its section headers are malformed", what);
    }
    /* With 0xff00 sections or more, the count is section 0's size. */
    if (shnum == 0) {
        shnum = section_at(bytes + shoff).size;
    }
    if (shnum > (size - shoff) / shentsize) {
        return pc_fail(PC_FAILED, "%s: its section headers run past the end of the file", what);
    }
    for (uint64_t i = 0; i < shnum; i++) {
        struct section table = section_at(bytes + shoff + i * shentsize);
        if (table.type != type) {
            continue;
        }
        if (table.entsize < SYMBOL_SIZE || !within(table.offset, table.size, size) || table.link >= shnum) {
            return pc_fail(PC_FAILED, "%s: its %s is malformed", what, name);
        }
        struct section names = section_at(bytes + shoff + table.link * shentsize);
        if (!within(names.offset, names.size, size)) {
            return pc_fail(PC_FAILED, "%s: the string table of its %s is malformed", what, name);
        }
        symbols->table = table;
        symbols->names = names;
        return 0;
    }
    return pc_fail(PC_FAILED, "%s has no %s", what, name);
}

int pc_elf_normalise_bytes(const char *what, unsigned char *bytes, size_t size, size_t *rewritten) {
    *rewritten = 0;
    struct symbols symbols;
    int status = find_symbols(what, bytes, size, SHT_SYMTAB, ".symtab", &symbols);
    if (status) {
        return status;
    }
    unsigned char *names = bytes + symbols.names.offset;
    for (uint64_t at = 0; at + SYMBOL_SIZE <= symbols.table.size; at += symbols.table.entsize) {
        const unsigned char *symbol = bytes + symbols.table.offset + at;
        unsigned char *digits = pid_digits(names, le32(symbol), symbols.names.size, (symbol[4] & 0xf) == STT_FILE);
        if (digits) {
            memset(digits, '0', PID_DIGITS);
            (*rewritten)++;
        }
    }
    return 0;
}

int pc_elf_defines(const char *path, const char *symbol, int *defined) {
    *defined = 0;
    char *text = NULL;
    size_t len = 0;
    struct symbols symbols;
    int status = pc_read_file(path, &text, &len);
    const unsigned char *bytes = (const unsigned char *)text;
    if (!status) {
        status = find_symbols(path, bytes, len, SHT_DYNSYM, ".dynsym", &symbols);
    }
    if (!status) {
        /* The name and the NUL that ends it. */
        size_t name_size = strlen(symbol) + 1;
        const unsigned char *names = bytes + symbols.names.offset;
        for (uint64_t at = 0; !*defined && at + SYMBOL_SIZE <= symbols.table.size; at += symbols.table.entsize) {
            const unsigned char *entry = bytes + symbols.table.offset + at;
            uint64_t name = le32(entry);
            *defined = le16(entry + 6) != SHN_UNDEF && within(name, name_size, symbols.names.size) &&
                       memcmp(names + name, symbol, name_size) == 0;
        }
    }
    free(text);
    return status;
}

int pc_elf_normalise(const char *path) {
    char *text = NULL;
    size_t len = 0;
    int status = pc_read_file(path, &text, &len);
    size_t rewritten = 0;
    if (!status) {
        status = pc_elf_normalise_bytes(path, (unsigned char *)text, len, &rewritten);
    }
    if (!status && rewritten > 0) {
        int fd = open(path, O_WRONLY);
        if (fd < 0) {
            status = pc_fail(PC_FAILED, "cannot write %s: %s", path, strerror(errno));
        }
        size_t done = 0;
        while (fd >= 0 && !status && done < len) {
            ssize_t put = pwrite(fd, text + done, len - done, (off_t)done);
            if (put > 0) {
                done += (size_t)put;
            } else if (put == 0 || errno != EINTR) {
                status = pc_fail(PC_FAILED, "cannot write %s: %s", path, put == 0 ? "no progress" : strerror(errno));
            }
        }
        if (fd >= 0 && close(fd) != 0 && !status) {
            status = pc_fail(PC_FAILED, "cannot write %s: %s", path, strerror(errno));
        }
    }
    free(text);
    return status;
}
