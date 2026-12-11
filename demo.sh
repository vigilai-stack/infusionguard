#!/bin/sh
# Sangeeta Sinha | VigilAI Solutions LLC
# Build the demo, run it, then verify the audit log it wrote.
# Run from the project directory: ./demo.sh

set -eu

ROOT=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
cd "$ROOT"

BUILD_DIR=/tmp/ig-build
BIN="$BUILD_DIR/infusionguard"
LOG=/tmp/ig-demo.log
STATUS=/tmp/ig-demo.status

make demo OUTDIR="$BUILD_DIR"

rm -f "$LOG" "$STATUS"

# Run the demo with live output. The subshell saves the demo exit code
# to a file because the pipe to tee would hide it.
( "$BIN" demo; echo "$?" > "$STATUS" ) 2>&1 | tee "$LOG"
rc=$(cat "$STATUS")
if [ "$rc" -ne 0 ]; then
    echo "demo failed (exit $rc), see $LOG"
    exit "$rc"
fi

"$BIN" verify run/audit.log

URL=$(grep -o 'http://127\.0\.0\.1:[0-9]*/dashboard/index.html' "$LOG" | head -n 1 || true)
if [ -n "$URL" ]; then
    echo "dashboard was served at: $URL"
else
    echo "dashboard URL not found in the demo log"
fi
