/* Sangeeta Sinha | VigilAI Solutions LLC */
#ifndef IG_TEST_H
#define IG_TEST_H

#include <stdio.h>

static int ig_tests_run = 0;
static int ig_tests_failed = 0;

#define IG_CHECK(cond) do { ig_tests_run++; if (!(cond)) { ig_tests_failed++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

#define IG_CHECK_MSG(cond, ...) do { ig_tests_run++; if (!(cond)) { ig_tests_failed++; printf("FAIL %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static inline int ig_test_finish(const char *name) {
    printf("%s: %d checks, %d failed\n", name, ig_tests_run, ig_tests_failed);
    return ig_tests_failed ? 1 : 0;
}

#endif
