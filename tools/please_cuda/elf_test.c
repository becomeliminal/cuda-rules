/*
 * Object normalisation, on testdata/tmpxft.o: an ELF64 object compiled from a
 * file named as nvcc names its host compile's temporary file, with a dynamic
 * initialiser, so its STT_FILE symbol is
 * tmpxft_0001091e_00000000-6_vector_add.cudafe1.cpp and the function that runs
 * its initialiser is _GLOBAL__sub_I_tmpxft_0001091e_00000000_6_vector_add.cudafe1.cpp.
 * testdata holds the source and the command that made it.
 */
#include "test_support.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NAME "tmpxft_0001091e_00000000-6_vector_add.cudafe1.cpp"
#define NORMAL_NAME "tmpxft_00000000_00000000-6_vector_add.cudafe1.cpp"
#define SUB_NAME "_GLOBAL__sub_I_tmpxft_0001091e_00000000_6_vector_add.cudafe1.cpp"
#define NORMAL_SUB_NAME "_GLOBAL__sub_I_tmpxft_00000000_00000000_6_vector_add.cudafe1.cpp"

/* Where needle starts in bytes; the test fails when it is not there once. */
static size_t find_once(const unsigned char *bytes, size_t len, const char *needle) {
    size_t needle_len = strlen(needle);
    size_t found = len;
    size_t count = 0;
    for (size_t i = 0; i + needle_len <= len; i++) {
        if (memcmp(bytes + i, needle, needle_len) == 0) {
            found = i;
            count++;
        }
    }
    CHECK(count == 1);
    return found;
}

static unsigned char *copy(const unsigned char *bytes, size_t len) {
    unsigned char *copied = pc_alloc(len);
    memcpy(copied, bytes, len);
    return copied;
}

static uint64_t le(const unsigned char *p, int size) {
    uint64_t value = 0;
    for (int i = size - 1; i >= 0; i--) {
        value = value << 8 | p[i];
    }
    return value;
}

/* The fixture with its .symtab's section type set to SHT_NULL. */
static unsigned char *without_symtab(const unsigned char *bytes, size_t len) {
    unsigned char *changed = copy(bytes, len);
    uint64_t shoff = le(changed + 0x28, 8);
    uint64_t shentsize = le(changed + 0x3a, 2);
    uint64_t shnum = le(changed + 0x3c, 2);
    int found = 0;
    for (uint64_t i = 0; i < shnum; i++) {
        unsigned char *type = changed + shoff + i * shentsize + 4;
        if (le(type, 4) == 2) {
            memset(type, 0, 4);
            found = 1;
        }
    }
    CHECK(found);
    return changed;
}

static void test_rewrite(const unsigned char *fixture, size_t len) {
    /* The digits in both names become zeros, and no other byte changes. */
    unsigned char *want = copy(fixture, len);
    memcpy(want + find_once(fixture, len, NAME), NORMAL_NAME, strlen(NORMAL_NAME));
    memcpy(want + find_once(fixture, len, SUB_NAME), NORMAL_SUB_NAME, strlen(NORMAL_SUB_NAME));
    unsigned char *bytes = copy(fixture, len);
    size_t rewritten = 0;
    CHECK(pc_elf_normalise_bytes("tmpxft.o", bytes, len, &rewritten) == 0);
    CHECK(rewritten == 2);
    CHECK(memcmp(bytes, want, len) == 0);

    /* Normalising again changes nothing. */
    CHECK(pc_elf_normalise_bytes("tmpxft.o", bytes, len, &rewritten) == 0);
    CHECK(memcmp(bytes, want, len) == 0);
    free(bytes);
    free(want);
}

/* The fixture with its initialiser function renamed: name, the same length
 * as SUB_NAME, written over it. */
static unsigned char *with_sub_name(const unsigned char *fixture, size_t len, const char *name) {
    CHECK(strlen(name) == strlen(SUB_NAME));
    unsigned char *renamed = copy(fixture, len);
    memcpy(renamed + find_once(fixture, len, SUB_NAME), name, strlen(name));
    return renamed;
}

static void test_sub_names(const unsigned char *fixture, size_t len) {
    /* A destructor function's digits are zeroed too. */
    unsigned char *bytes = with_sub_name(fixture, len, "_GLOBAL__sub_D_tmpxft_0001091e_00000000_6_vector_add.cudafe1.cpp");
    size_t rewritten = 0;
    CHECK(pc_elf_normalise_bytes("tmpxft.o", bytes, len, &rewritten) == 0);
    CHECK(rewritten == 2);
    find_once(bytes, len, "_GLOBAL__sub_D_tmpxft_00000000_00000000_6_vector_add.cudafe1.cpp");
    free(bytes);

    /* A name that only looks like one is left as it is: another letter, or
     * digits that are not hex. */
    const char *others[] = {
        "_GLOBAL__sub_X_tmpxft_0001091e_00000000_6_vector_add.cudafe1.cpp",
        "_GLOBAL__sub_I_tmpxft_0001091g_00000000_6_vector_add.cudafe1.cpp",
        "_GLOBAL__sub_I_tmpxfu_0001091e_00000000_6_vector_add.cudafe1.cpp",
    };
    for (size_t i = 0; i < sizeof others / sizeof *others; i++) {
        bytes = with_sub_name(fixture, len, others[i]);
        CHECK(pc_elf_normalise_bytes("tmpxft.o", bytes, len, &rewritten) == 0);
        CHECK(rewritten == 1);
        find_once(bytes, len, others[i]);
        free(bytes);
    }
}

static void test_file(const unsigned char *fixture, size_t len, const char *dir) {
    char *path = pc_format("%s/k.cu.o", dir);
    test_write(path, (const char *)fixture, len, 0644);
    CHECK(pc_elf_normalise(path) == 0);
    size_t got_len = 0;
    unsigned char *got = (unsigned char *)test_read(path, &got_len);
    /* The file holds what normalising the bytes in memory gives. */
    unsigned char *want = copy(fixture, len);
    size_t rewritten = 0;
    CHECK(pc_elf_normalise_bytes("tmpxft.o", want, len, &rewritten) == 0);
    CHECK(rewritten == 2);
    CHECK(got_len == len);
    CHECK(memcmp(got, want, len) == 0);
    free(want);
    free(got);
    free(path);
}

static void check_refused(const char *what, unsigned char *bytes, size_t len, const char *message) {
    size_t rewritten = 0;
    CHECK(pc_elf_normalise_bytes(what, bytes, len, &rewritten) == PC_FAILED);
    CHECK_STRING(pc_error, message);
    CHECK(rewritten == 0);
}

static void test_refused(const unsigned char *fixture, size_t len, const char *dir) {
    unsigned char text[] = "not an object\n";
    check_refused("text", text, sizeof text - 1, "text is not a little-endian ELF64 file");

    unsigned char *elf32 = copy(fixture, len);
    elf32[4] = 1;
    check_refused("elf32", elf32, len, "elf32 is not a little-endian ELF64 file");
    free(elf32);
    unsigned char *big = copy(fixture, len);
    big[5] = 2;
    check_refused("big", big, len, "big is not a little-endian ELF64 file");
    free(big);
    unsigned char *short_header = copy(fixture, 40);
    check_refused("short", short_header, 40, "short is not a little-endian ELF64 file");
    free(short_header);

    unsigned char *no_symtab = without_symtab(fixture, len);
    check_refused("stripped", no_symtab, len, "stripped has no .symtab");
    free(no_symtab);

    /* Cut before its section headers end. */
    unsigned char *cut = copy(fixture, len);
    check_refused("cut", cut, len - 8, "cut: its section headers run past the end of the file");
    free(cut);

    /* The file form exits 1 too, and leaves the file as it was. */
    char *path = pc_format("%s/text.o", dir);
    test_write(path, "not an object\n", 14, 0644);
    CHECK(pc_elf_normalise(path) == PC_FAILED);
    char *left = test_read(path, NULL);
    CHECK_STRING(left, "not an object\n");
    free(left);
    free(path);
}

int main(void) {
    test_start("elf_test");
    size_t len = 0;
    char *fixture_path = test_data("FIXTURE");
    unsigned char *fixture = (unsigned char *)test_read(fixture_path, &len);
    free(fixture_path);
    char *dir = test_scratch();
    test_rewrite(fixture, len);
    test_sub_names(fixture, len);
    test_file(fixture, len, dir);
    test_refused(fixture, len, dir);
    free(dir);
    free(fixture);
    test_passed();
    return 0;
}
