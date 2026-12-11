/* Sangeeta Sinha | VigilAI Solutions LLC */
#ifndef IG_SHA256_H
#define IG_SHA256_H

#include "common.h"

/* SHA-256, implemented from FIPS 180-4. Used only to chain the audit log. */
typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    unsigned char data[64];
    uint32_t datalen;
} ig_sha256_ctx_t;

void ig_sha256_init(ig_sha256_ctx_t *ctx);
void ig_sha256_update(ig_sha256_ctx_t *ctx, const unsigned char *data, size_t len);
void ig_sha256_final(ig_sha256_ctx_t *ctx, unsigned char hash[32]);
void ig_sha256(const unsigned char *data, size_t len, unsigned char hash[32]);

#endif
