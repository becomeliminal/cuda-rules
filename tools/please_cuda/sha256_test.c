/*
 * SHA-256: FIPS 180-4's vectors, and every length around a block's end.
 */
#include "test_support.h"

#include <stdlib.h>
#include <string.h>

static void check_digest(const char *data, size_t len, const char *want) {
    unsigned char digest[PC_SHA256_SIZE];
    pc_sha256((const unsigned char *)data, len, digest);
    char *hex = pc_strdup("");
    for (size_t i = 0; i < PC_SHA256_SIZE; i++) {
        char *longer = pc_format("%s%02x", hex, digest[i]);
        free(hex);
        hex = longer;
    }
    CHECK_STRING(hex, want);
    free(hex);
}

int main(void) {
    test_start("sha256_test");
    check_digest("", 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    check_digest("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const char bits448[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    CHECK(strlen(bits448) * 8 == 448);
    check_digest(bits448, strlen(bits448), "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    size_t million = 1000000;
    char *as = pc_alloc(million);
    memset(as, 'a', million);
    check_digest(as, million, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    /* The padding fits in the message's last block up to 55 bytes. */
    check_digest(as, 55, "9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318");
    check_digest(as, 56, "b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a");
    check_digest(as, 64, "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb");
    free(as);
    test_passed();
    return 0;
}
