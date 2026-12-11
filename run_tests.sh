#!/bin/sh
# Sangeeta Sinha | VigilAI Solutions LLC
# Build every test binary with gcc -Wall -Wextra and run them.
# Prints PASS/FAIL per test and a summary. Exits non-zero on any failure.
# A test whose source is missing is reported as MISSING and fails the run.
# Build outputs go to /tmp, not the project tree.

set -u

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
BUILD_DIR=/tmp/ig-tests
CC=${CC:-gcc}
CFLAGS="-std=c99 -Wall -Wextra -O2 -I $ROOT/src -I $ROOT/tests"
LDLIBS="-lpthread"

TESTS="test_pump test_monitor test_faults test_audit test_sha256 test_platform test_safety test_integration"
CORE_SRCS="src/pump.c src/monitor.c src/faults.c src/audit.c src/sha256.c src/qnx_platform.c"
CORE_SRCS_ABS=""
for s in $CORE_SRCS; do
    CORE_SRCS_ABS="$CORE_SRCS_ABS $ROOT/$s"
done

mkdir -p "$BUILD_DIR" || exit 1

pass=0
fail=0
failed_list=""

for t in $TESTS; do
    src="$ROOT/tests/$t.c"
    bin="$BUILD_DIR/$t"
    if [ ! -f "$src" ]; then
        echo "MISSING $t (no tests/$t.c yet)"
        fail=$((fail + 1))
        failed_list="$failed_list $t"
        continue
    fi

    # Check the core sources the test links against.
    missing_core=""
    for s in $CORE_SRCS; do
        [ -f "$ROOT/$s" ] || missing_core="$missing_core $s"
    done
    if [ -n "$missing_core" ]; then
        echo "MISSING $t (core sources not written yet:$missing_core)"
        fail=$((fail + 1))
        failed_list="$failed_list $t"
        continue
    fi

    if ! $CC $CFLAGS "$src" $CORE_SRCS_ABS -o "$bin" $LDLIBS > "$BUILD_DIR/$t.build.log" 2>&1; then
        echo "FAIL $t (build failed, see $BUILD_DIR/$t.build.log)"
        cat "$BUILD_DIR/$t.build.log"
        fail=$((fail + 1))
        failed_list="$failed_list $t"
        continue
    fi

    if "$bin" > "$BUILD_DIR/$t.run.log" 2>&1; then
        echo "PASS $t"
        cat "$BUILD_DIR/$t.run.log"
        pass=$((pass + 1))
    else
        echo "FAIL $t (exit $?)"
        cat "$BUILD_DIR/$t.run.log"
        fail=$((fail + 1))
        failed_list="$failed_list $t"
    fi
done

echo "----"
echo "tests: $pass passed, $fail failed"
if [ "$fail" -gt 0 ]; then
    echo "failed:$failed_list"
    exit 1
fi
exit 0
