/* Sangeeta Sinha | VigilAI Solutions LLC */
#include <string.h>

#include "../src/sha256.h"
#include "test.h"

/* Expected digests as hex strings. */
static void hex_of(const unsigned char hash[32], char out[65]) {
    static const char hex[] = "0123456789abcdef";
    int i;

    for (i = 0; i < 32; i++) {
        out[i * 2] = hex[(hash[i] >> 4) & 0x0f];
        out[i * 2 + 1] = hex[hash[i] & 0x0f];
    }
    out[64] = '\0';
}

static void check_hex(const unsigned char hash[32], const char *want) {
    char got[65];

    hex_of(hash, got);
    IG_CHECK_MSG(strcmp(got, want) == 0, "got %s want %s", got, want);
}

int main(void) {
    unsigned char hash[32];
    unsigned char buf[100];
    ig_sha256_ctx_t ctx;
    int i;

    /* Empty string, FIPS 180-4 test vector. */
    ig_sha256((const unsigned char *)"", 0, hash);
    check_hex(hash, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

    /* "abc", FIPS 180-4 test vector. */
    ig_sha256((const unsigned char *)"abc", 3, hash);
    check_hex(hash, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    /* 56-byte FIPS 180-4 vector, crosses into a second block when padded. */
    ig_sha256((const unsigned char *)"abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
              56, hash);
    check_hex(hash, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");

    /* 100 bytes of 'a', crosses a block boundary. Expected value was
       computed independently with sha256sum before this test was written. */
    memset(buf, 'a', sizeof(buf));
    ig_sha256(buf, sizeof(buf), hash);
    check_hex(hash, "2816597888e4a0d3a36b82b83316ab32680eb8f00f8cd3b904d681246d285a0e");

    /* Same 100 bytes fed in two chunks must give the same digest. */
    ig_sha256_init(&ctx);
    ig_sha256_update(&ctx, buf, 37);
    ig_sha256_update(&ctx, buf + 37, 63);
    ig_sha256_final(&ctx, hash);
    check_hex(hash, "2816597888e4a0d3a36b82b83316ab32680eb8f00f8cd3b904d681246d285a0e");

    /* One byte at a time must also agree. */
    ig_sha256_init(&ctx);
    for (i = 0; i < 100; i++) {
        ig_sha256_update(&ctx, buf + i, 1);
    }
    ig_sha256_final(&ctx, hash);
    check_hex(hash, "2816597888e4a0d3a36b82b83316ab32680eb8f00f8cd3b904d681246d285a0e");

    /* Exactly one full block (64 bytes) of 'a'. */
    ig_sha256(buf, 64, hash);
    check_hex(hash, "ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb");

    return ig_test_finish("test_sha256");
}
