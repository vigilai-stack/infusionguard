/* Sangeeta Sinha | VigilAI Solutions LLC */
#include <stdio.h>
#include <string.h>
#include <inttypes.h>

#include "audit.h"
#include "sha256.h"

/* Append-only, hash-chained safety log. One text line per entry:
   seq when_us event detail prev_hash_hex hash_hex
   The hash input for an entry is the text
   seq:when_us:event:detail:prev_hash_hex
   hashed with SHA-256. There is no edit or delete call. */

void ig_audit_hash_hex(const unsigned char hash[IG_AUDIT_HASH_LEN], char out[65]) {
    static const char hex[] = "0123456789abcdef";
    int i;

    for (i = 0; i < IG_AUDIT_HASH_LEN; i++) {
        out[i * 2] = hex[(hash[i] >> 4) & 0x0f];
        out[i * 2 + 1] = hex[hash[i] & 0x0f];
    }
    out[64] = '\0';
}

static int ig_hex_val(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

/* Parse 64 lowercase hex chars into 32 bytes. Returns 0 on success. */
static int ig_hex_parse(const char *text, unsigned char out[IG_AUDIT_HASH_LEN]) {
    int i;

    for (i = 0; i < IG_AUDIT_HASH_LEN; i++) {
        int hi = ig_hex_val(text[i * 2]);
        int lo = ig_hex_val(text[i * 2 + 1]);

        if (hi < 0 || lo < 0) {
            return IG_ERR;
        }
        out[i] = (unsigned char)((hi << 4) | lo);
    }
    return IG_OK;
}

/* Hash one entry from its fields and write the hex form. */
static void ig_entry_hash(uint64_t seq, ig_time_us when_us, const char *event,
                          const char *detail, const unsigned char prev_hash[IG_AUDIT_HASH_LEN],
                          char hash_hex[65]) {
    char prev_hex[65];
    char input[512];
    unsigned char hash[IG_AUDIT_HASH_LEN];

    ig_audit_hash_hex(prev_hash, prev_hex);
    snprintf(input, sizeof(input), "%" PRIu64 ":%" PRIu64 ":%s:%s:%s",
             seq, when_us, event, detail, prev_hex);
    ig_sha256((const unsigned char *)input, strlen(input), hash);
    ig_audit_hash_hex(hash, hash_hex);
}

/* Write one entry line to the open file. The caller keeps count and
   last_hash in step. Returns 0 on success. */
static int ig_write_entry(ig_audit_t *a, uint64_t seq, ig_time_us when_us,
                          const char *event, const char *detail) {
    char prev_hex[65];
    char hash_hex[65];
    unsigned char hash[IG_AUDIT_HASH_LEN];
    char input[512];

    ig_audit_hash_hex(a->last_hash, prev_hex);
    snprintf(input, sizeof(input), "%" PRIu64 ":%" PRIu64 ":%s:%s:%s",
             seq, when_us, event, detail, prev_hex);
    ig_sha256((const unsigned char *)input, strlen(input), hash);
    ig_audit_hash_hex(hash, hash_hex);

    if (fprintf(a->fp, "%" PRIu64 " %" PRIu64 " %s %s %s %s\n",
                seq, when_us, event, detail, prev_hex, hash_hex) < 0) {
        return IG_ERR;
    }
    if (fflush(a->fp) != 0) {
        return IG_ERR;
    }
    memcpy(a->last_hash, hash, IG_AUDIT_HASH_LEN);
    a->count = seq + 1;
    return IG_OK;
}

int ig_audit_open(ig_audit_t *a, const char *path) {
    size_t len;

    if (a == NULL || path == NULL) {
        return IG_ERR;
    }
    len = strlen(path);
    if (len == 0 || len >= sizeof(a->path)) {
        return IG_ERR;
    }

    a->fp = fopen(path, "w");
    if (a->fp == NULL) {
        return IG_ERR;
    }
    memcpy(a->path, path, len + 1);
    a->count = 0;
    memset(a->last_hash, 0, IG_AUDIT_HASH_LEN);

    if (ig_write_entry(a, 0, 0, "GENESIS", "log_open") != IG_OK) {
        fclose(a->fp);
        a->fp = NULL;
        return IG_ERR;
    }
    return IG_OK;
}

int ig_audit_append(ig_audit_t *a, ig_time_us when_us, const char *event, const char *detail) {
    if (a == NULL || a->fp == NULL || event == NULL || detail == NULL) {
        return IG_ERR;
    }
    if (event[0] == '\0' || strlen(event) >= IG_AUDIT_EVENT_LEN) {
        return IG_ERR;
    }
    if (detail[0] == '\0' || strlen(detail) >= IG_AUDIT_DETAIL_LEN) {
        return IG_ERR;
    }
    if (strchr(event, ' ') != NULL || strchr(detail, ' ') != NULL) {
        return IG_ERR;
    }
    return ig_write_entry(a, a->count, when_us, event, detail);
}

int ig_audit_verify(const char *path) {
    FILE *fp;
    char line[512];
    char event[IG_AUDIT_EVENT_LEN];
    char detail[IG_AUDIT_DETAIL_LEN];
    char prev_hex[65];
    char hash_hex[65];
    unsigned char prev_hash[IG_AUDIT_HASH_LEN];
    unsigned char expect_prev[IG_AUDIT_HASH_LEN];
    unsigned char stored_hash[IG_AUDIT_HASH_LEN];
    uint64_t seq;
    ig_time_us when_us;
    int failures = 0;
    uint64_t expect_seq = 0;
    int entries = 0;

    if (path == NULL) {
        return IG_ERR;
    }
    fp = fopen(path, "r");
    if (fp == NULL) {
        return IG_ERR;
    }

    memset(expect_prev, 0, IG_AUDIT_HASH_LEN);
    while (fgets(line, sizeof(line), fp) != NULL) {
        char want_hex[65];
        int n;

        entries++;
        n = sscanf(line, "%" SCNu64 " %" SCNu64 " %31s %127s %64s %64s",
                   &seq, &when_us, event, detail, prev_hex, hash_hex);
        if (n != 6) {
            failures++;
            continue;
        }
        if (seq != expect_seq) {
            failures++;
        }
        if (ig_hex_parse(prev_hex, prev_hash) != IG_OK ||
            ig_hex_parse(hash_hex, stored_hash) != IG_OK) {
            failures++;
            continue;
        }
        if (memcmp(prev_hash, expect_prev, IG_AUDIT_HASH_LEN) != 0) {
            failures++;
        }
        ig_entry_hash(seq, when_us, event, detail, prev_hash, want_hex);
        if (strcmp(want_hex, hash_hex) != 0) {
            failures++;
        }
        memcpy(expect_prev, stored_hash, IG_AUDIT_HASH_LEN);
        expect_seq = seq + 1;
    }
    fclose(fp);

    if (entries == 0) {
        return 1;
    }
    return failures;
}

void ig_audit_close(ig_audit_t *a) {
    if (a == NULL) {
        return;
    }
    if (a->fp != NULL) {
        fclose(a->fp);
        a->fp = NULL;
    }
}
