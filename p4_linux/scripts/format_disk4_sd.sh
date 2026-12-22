#!/usr/bin/env bash
set -euo pipefail

EXPECTED_BYTES=62534975488
KIT="/mnt/e/papp_work/p4_linux_box/p4_sd_kit.tar.gz"
LOG="/mnt/e/papp_work/p4_linux_box/format_disk4_wsl.log"
exec > >(tee "$LOG") 2>&1

echo "=== Scanning WSL block devices for exact 64GB SD card ($EXPECTED_BYTES bytes) ==="
DEV=""
for d in /sys/block/sd*; do
    [ -e "$d/size" ] || continue
    sectors=$(cat "$d/size")
    bytes=$((sectors * 512))
    name=$(basename "$d")
    echo "  /dev/$name : $bytes bytes"
    if [ "$bytes" -eq "$EXPECTED_BYTES" ]; then
        DEV="/dev/$name"
    fi
done

if [ -z "$DEV" ]; then
    echo "ERROR: Could not find block device matching exactly $EXPECTED_BYTES bytes!" >&2
    exit 1
fi

echo "=== Found exact target: $DEV ==="
umount "${DEV}"* 2>/dev/null || true

echo "=== Partitioning $DEV (p1 = 4 GiB FAT32, p2 = remaining ~54 GiB ext4) ==="
wipefs -a "$DEV"
sfdisk "$DEV" << 'EOF'
label: dos
start=2048, size=8388608, type=c
start=8390656, type=83
EOF

partprobe "$DEV" 2>/dev/null || true
sleep 2

P1="${DEV}1"
P2="${DEV}2"
[ -b "$P1" ] && [ -b "$P2" ] || { echo "ERROR: Partitions $P1 / $P2 not found!" >&2; ls -la "${DEV}"*; exit 1; }

echo "=== Formatting $P1 (FAT32 'P4SHARE') and $P2 (ext4 'P4LINUX') ==="
if ! command -v mkfs.vfat >/dev/null 2>&1; then
    echo "NOTE: mkfs.vfat missing; installing dosfstools..."
    apt-get update -qq && apt-get install -y -qq dosfstools
fi
mkfs.vfat -F 32 -n P4SHARE "$P1"
mkfs.ext4 -F -L P4LINUX -O ^metadata_csum_seed "$P2"

echo "=== Mounting $P2 and extracting $KIT ==="
MNT="/tmp/p4sd_mnt"
mkdir -p "$MNT"
mount "$P2" "$MNT"
tar -xzf "$KIT" -C "$MNT"
chmod +x "$MNT/opt/bin/"* "$MNT/opt/init.sh" "$MNT/opt/agents/"*.py "$MNT/opt/skills/py/"*.py

echo "=== Creating 128 MiB high-speed swapfile at /sd/swapfile ==="
dd if=/dev/zero of="$MNT/swapfile" bs=1M count=128 status=progress
chmod 600 "$MNT/swapfile"
mkswap "$MNT/swapfile"

echo "=== Verifying staged /sd contents ==="
ls -la "$MNT"
ls -la "$MNT/opt/bin"
df -h "$MNT"

sync
umount "$MNT"
rmdir "$MNT"
echo "=== ALL DONE: Disk 4 formatted and populated cleanly! ==="
