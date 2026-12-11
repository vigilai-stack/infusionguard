#!/bin/sh
# Sangeeta Sinha | VigilAI Solutions LLC
# Runs on the QNX 8.0 target at boot: every test program, then the demo
# (fast mode, then real time), then the audit-log check. Output goes to
# /data/home/root/ig/qnx_results.log and to the console.
cd /data/home/root/ig || exit 1
LOG=/data/home/root/ig/qnx_results.log
{
echo "IG-BEGIN"
echo "== uname -a"; uname -a
echo "== date"; date
pass=0; fail=0
for t in test_pump test_monitor test_faults test_audit test_sha256 test_platform test_safety test_integration; do
  echo "== $t"
  if ./$t; then echo "PASS $t"; pass=$((pass+1)); else echo "FAIL $t (exit $?)"; fail=$((fail+1)); fi
done
echo "----"
echo "IG-TESTS: $pass passed, $fail failed"
echo "== infusionguard demo --fast"
./infusionguard demo --fast; echo "IG-DEMO-FAST-EXIT: $?"
echo "== infusionguard verify run/audit.log (fast run)"
./infusionguard verify run/audit.log; echo "IG-VERIFY-FAST-EXIT: $?"
echo "== infusionguard demo (real time)"
./infusionguard demo; echo "IG-DEMO-EXIT: $?"
echo "== infusionguard verify run/audit.log (real-time run)"
./infusionguard verify run/audit.log; echo "IG-VERIFY-EXIT: $?"
echo "IG-ALL-DONE"
} > $LOG 2>&1
cat $LOG
