/* Sangeeta Sinha | VigilAI Solutions LLC */
#include <stdio.h>
#include <string.h>

#include "../src/audit.h"
#include "test.h"

#define LOG_A "/tmp/ig_audit_a.log"
#define LOG_B "/tmp/ig_audit_b.log"
#define LOG_C "/tmp/ig_audit_c.log"

/* Read the whole file into buf, return its length or -1. */
static long read_file(const char *path, char *buf, size_t cap) {
    FILE *fp = fopen(path, "r");
    long n;

    if (fp == NULL) {
        return -1;
    }
    n = (long)fread(buf, 1, cap - 1, fp);
    fclose(fp);
    if (n < 0) {
        return -1;
    }
    buf[n] = '\0';
    return n;
}

int main(void) {
    ig_audit_t a;
    unsigned char hash[32];
    char hex[65];
    char buf[4096];
    long n;
    FILE *fp;

    /* ig_audit_hash_hex writes 64 lowercase hex chars plus a terminator. */
    memset(hash, 0, sizeof(hash));
    ig_audit_hash_hex(hash, hex);
    IG_CHECK(strlen(hex) == 64);
    IG_CHECK(strcmp(hex, "0000000000000000000000000000000000000000000000000000000000000000") == 0);
    memset(hash, 0xab, sizeof(hash));
    ig_audit_hash_hex(hash, hex);
    IG_CHECK(strcmp(hex, "abababababababababababababababababababababababababababababababab") == 0);

    /* Open writes a genesis entry. */
    IG_CHECK(ig_audit_open(&a, LOG_A) == IG_OK);
    IG_CHECK(a.count == 1);
    ig_audit_close(&a);
    n = read_file(LOG_A, buf, sizeof(buf));
    IG_CHECK(n > 0);
    IG_CHECK(strncmp(buf, "0 0 GENESIS log_open ", 21) == 0);
    IG_CHECK(strstr(buf, " 0000000000000000000000000000000000000000000000000000000000000000 ") != NULL);
    IG_CHECK(ig_audit_verify(LOG_A) == 0);

    /* Several appends, then verify returns 0. */
    IG_CHECK(ig_audit_open(&a, LOG_B) == IG_OK);
    IG_CHECK(ig_audit_append(&a, 1000, "PUMP_START", "rate_100_ml_h") == IG_OK);
    IG_CHECK(ig_audit_append(&a, 2000, "DOSE_CHECK", "ok") == IG_OK);
    IG_CHECK(ig_audit_append(&a, 3000, "LIMIT_HIT", "rate_capped") == IG_OK);
    IG_CHECK(ig_audit_append(&a, 4000, "PUMP_STOP", "done") == IG_OK);
    IG_CHECK(a.count == 5);
    ig_audit_close(&a);
    IG_CHECK(ig_audit_verify(LOG_B) == 0);

    /* Appending after reopening keeps the chain valid. Open truncates
       and starts a new chain, so reopen the same path, append again,
       and the new chain must still verify. */
    IG_CHECK(ig_audit_open(&a, LOG_C) == IG_OK);
    IG_CHECK(ig_audit_append(&a, 1000, "PUMP_START", "rate_100_ml_h") == IG_OK);
    ig_audit_close(&a);
    IG_CHECK(ig_audit_verify(LOG_C) == 0);
    IG_CHECK(ig_audit_open(&a, LOG_C) == IG_OK);
    IG_CHECK(ig_audit_append(&a, 5000, "PUMP_START", "rate_50_ml_h") == IG_OK);
    IG_CHECK(ig_audit_append(&a, 6000, "PUMP_STOP", "done") == IG_OK);
    ig_audit_close(&a);
    IG_CHECK(ig_audit_verify(LOG_C) == 0);

    /* Tampering with one byte makes verify return more than 0. */
    n = read_file(LOG_B, buf, sizeof(buf));
    IG_CHECK(n > 0);
    fp = fopen(LOG_B, "r+");
    IG_CHECK(fp != NULL);
    if (fp != NULL) {
        /* Byte 4 is the 'G' of GENESIS on the first line. */
        fseek(fp, 4, SEEK_SET);
        fputc('H', fp);
        fclose(fp);
    }
    IG_CHECK(ig_audit_verify(LOG_B) > 0);

    /* A bad detail (space in it) is refused, and the chain stays valid. */
    IG_CHECK(ig_audit_open(&a, LOG_A) == IG_OK);
    IG_CHECK(ig_audit_append(&a, 1000, "PUMP_START", "bad detail") != IG_OK);
    IG_CHECK(ig_audit_append(&a, 1000, "PUMP_START", "rate_100_ml_h") == IG_OK);
    ig_audit_close(&a);
    IG_CHECK(ig_audit_verify(LOG_A) == 0);

    /* Verify on a missing file returns an error (non-zero). */
    IG_CHECK(ig_audit_verify("/tmp/ig_audit_no_such_file.log") != 0);

    /* A file with a garbage line fails verify. */
    fp = fopen(LOG_A, "a");
    IG_CHECK(fp != NULL);
    if (fp != NULL) {
        fputs("this is not a log line\n", fp);
        fclose(fp);
    }
    IG_CHECK(ig_audit_verify(LOG_A) > 0);

    return ig_test_finish("test_audit");
}
