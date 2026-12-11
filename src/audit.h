/* Sangeeta Sinha | VigilAI Solutions LLC */
#ifndef IG_AUDIT_H
#define IG_AUDIT_H

#include "common.h"
#include <stdio.h>

#define IG_AUDIT_HASH_LEN 32
#define IG_AUDIT_EVENT_LEN 32
#define IG_AUDIT_DETAIL_LEN 128

typedef struct {
    uint64_t seq;
    ig_time_us when_us;
    char event[IG_AUDIT_EVENT_LEN];
    char detail[IG_AUDIT_DETAIL_LEN];
    unsigned char prev_hash[IG_AUDIT_HASH_LEN];
    unsigned char hash[IG_AUDIT_HASH_LEN];
} ig_audit_entry_t;

typedef struct {
    FILE *fp;
    char path[256];
    uint64_t count;
    unsigned char last_hash[IG_AUDIT_HASH_LEN];
} ig_audit_t;

/* Append-only, hash-chained safety log. One text line per entry:
   seq when_us event detail prev_hash_hex hash_hex
   The hash input for an entry is the text
   seq:when_us:event:detail:prev_hash_hex
   hashed with SHA-256. The first entry is seq 0, event GENESIS, detail
   log_open, with a zero previous hash. There is no edit or delete call.
   Detail strings must be a single token with no spaces; use underscores.
   ig_audit_open creates the file and writes the genesis entry.
   ig_audit_verify returns 0 when the whole chain checks out, else the
   number of entries that fail. */
int ig_audit_open(ig_audit_t *a, const char *path);
int ig_audit_append(ig_audit_t *a, ig_time_us when_us, const char *event, const char *detail);
int ig_audit_verify(const char *path);
void ig_audit_close(ig_audit_t *a);
void ig_audit_hash_hex(const unsigned char hash[IG_AUDIT_HASH_LEN], char out[65]);

#endif
