#!/bin/bash
# Sangeeta Sinha | VigilAI Solutions LLC
# Build a QNX 8.0 x86_64 QEMU image (mkqnximage) that carries the InfusionGuard
# test programs, the demo and the dashboard, and runs them at boot.
#
# Run it from the repository root, with the QNX environment loaded, after:
#   make -f Makefile.qnx ARCH=x86_64 OUTDIR=qnx-out/x86_64
#   bash qnx/build-image.sh
# The image lands in qnx-vm/output/. Boot it with qnx/run-qemu.sh.
set -e
cd "$(dirname "$0")/.."

BIN=qnx-out/x86_64
VM=qnx-vm
TESTS="test_pump test_monitor test_faults test_audit test_sha256 test_platform test_safety test_integration"

for f in $TESTS infusionguard; do
    if [ ! -f "$BIN/$f" ]; then
        echo "missing $BIN/$f. Build first: make -f Makefile.qnx ARCH=x86_64 OUTDIR=qnx-out/x86_64"
        exit 1
    fi
done
if ! command -v mkqnximage >/dev/null 2>&1; then
    echo "mkqnximage not found. Load the QNX environment first (qnxsdp-env.bat or qnxsdp-env.sh)."
    exit 1
fi

# Stage everything the target needs.
mkdir -p "$VM/payload"
for f in $TESTS infusionguard; do cp "$BIN/$f" "$VM/payload/"; done
cp qnx/run_on_qnx.sh "$VM/payload/"
rm -rf "$VM/payload/dashboard"
cp -r dashboard "$VM/payload/dashboard"

cd "$VM"

# Step 1: create the stock image and the local/ customisation folder.
mkqnximage --type=qemu --arch=x86_64 --noprompt --force --ssh-ident=none \
    --hostname=infusionguard --data-size=200 --ram=1G

# Step 2: add the payload to the data partition.
{
    echo "# InfusionGuard payload"
    echo "[uid=0 gid=0 dperms=755 type=dir] home/root/ig"
    echo "[uid=0 gid=0 dperms=755 type=dir] home/root/ig/dashboard"
    echo "[uid=0 gid=0 dperms=755 type=dir] home/root/ig/dashboard/fairies"
    for f in $TESTS infusionguard run_on_qnx.sh; do
        echo "[uid=0 gid=0 perms=755] home/root/ig/$f=payload/$f"
    done
    for f in payload/dashboard/*.*; do
        echo "[uid=0 gid=0 perms=644] home/root/ig/dashboard/$(basename "$f")=$f"
    done
    for f in payload/dashboard/fairies/*; do
        echo "[uid=0 gid=0 perms=644] home/root/ig/dashboard/fairies/$(basename "$f")=$f"
    done
} > local/snippets/data_files.custom

# Step 3: run the payload once at boot.
if ! grep -q run_on_qnx.sh local/snippets/post_start.custom; then
    printf '\n# InfusionGuard: run the tests and the demo once at boot\nsh /data/home/root/ig/run_on_qnx.sh &\n' >> local/snippets/post_start.custom
fi

# Step 4: rebuild the image with the payload.
mkqnximage --noprompt --build
echo "image ready: $VM/output/ifs.bin and $VM/output/disk-qemu.vmdk"
