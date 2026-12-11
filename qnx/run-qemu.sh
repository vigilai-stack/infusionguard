#!/bin/bash
# Sangeeta Sinha | VigilAI Solutions LLC
# Boot the QNX 8.0 image from qnx/build-image.sh in QEMU (KVM when available),
# let the target run the InfusionGuard tests and demo at boot, save the serial
# console to qnx-vm/qemu-console.log, then stop the VM.
#
# Needs qemu-system-x86_64 (Linux, or WSL on Windows: sudo apt install qemu-system-x86).
#   bash qnx/run-qemu.sh
# From Windows:  wsl bash qnx/run-qemu.sh
cd "$(dirname "$0")/../qnx-vm" || exit 1
CONSOLE=qemu-console.log
TIMEOUT=${TIMEOUT:-1200}
if [ ! -f output/ifs.bin ] || [ ! -f output/disk-qemu.vmdk ]; then
    echo "no image in qnx-vm/output. Run: bash qnx/build-image.sh"
    exit 1
fi
: > "$CONSOLE"
ACCEL="--cpu max"
[ -w /dev/kvm ] && ACCEL="--enable-kvm --cpu host"
echo "starting QEMU ($ACCEL) at $(date)"
qemu-system-x86_64 -smp 2 $ACCEL -m 1G \
    -drive file=output/disk-qemu.vmdk,if=ide,id=drv0 \
    -netdev user,id=net0 \
    -device virtio-net-pci,netdev=net0,mac=52:54:00:ff:98:86 \
    -object rng-random,filename=/dev/urandom,id=rng0 -device virtio-rng-pci,rng=rng0 \
    -kernel output/ifs.bin -display none -serial file:"$CONSOLE" &
QPID=$!
start=$(date +%s)
while kill -0 $QPID 2>/dev/null; do
    if grep -q "IG-ALL-DONE" "$CONSOLE" 2>/dev/null; then
        sleep 5
        echo "target finished at $(date)"
        break
    fi
    if [ $(( $(date +%s) - start )) -gt "$TIMEOUT" ]; then
        echo "timeout after ${TIMEOUT}s"
        break
    fi
    sleep 5
done
kill $QPID 2>/dev/null
wait $QPID 2>/dev/null
echo "QEMU stopped at $(date)"
grep -E "checks, |IG-TESTS|IG-DEMO|IG-VERIFY" "$CONSOLE"
if grep -q "IG-TESTS: 8 passed, 0 failed" "$CONSOLE" && ! grep -q "^FAIL" "$CONSOLE"; then
    echo "QNX RUN: PASSED"
else
    echo "QNX RUN: FAILED (see qnx-vm/$CONSOLE)"
    exit 1
fi
