#!/bin/sh
# One-shot setup script executed on Pico #1 to format /dev/mmcblk0p2 (54 GB ext4),
# extract p4_sd_kit.tar.gz, create 128 MB swapfile, and enable boot auto-mount!
set -eu

echo "=== 1. Formatting /dev/mmcblk0p2 (~54 GB ext4 'P4LINUX') ==="
umount /sd 2>/dev/null || true
mke2fs -t ext4 -F -L P4LINUX /dev/mmcblk0p2

echo "=== 2. Mounting /sd and extracting /mnt/share/p4_sd_kit.tar.gz ==="
mkdir -p /sd
mount -t ext4 /dev/mmcblk0p2 /sd
tar -xzf /mnt/share/p4_sd_kit.tar.gz -C /sd
chmod +x /sd/opt/bin/* /sd/opt/init.sh /sd/opt/agents/*.py /sd/opt/skills/py/*.py

echo "=== 3. Creating 128 MiB high-speed swapfile at /sd/swapfile ==="
dd if=/dev/zero of=/sd/swapfile bs=1M count=128
chmod 600 /sd/swapfile
mkswap /sd/swapfile
swapon /sd/swapfile

echo "=== 4. Configuring persistent boot auto-mount (/persist/etc/fstab.extra + /persist/root/.profile) ==="
mkdir -p /persist/etc /persist/root /sd /mnt/share
cat > /persist/etc/fstab.extra << 'EOF'
/dev/mmcblk0p2 /sd ext4 defaults,noatime 0 0
/dev/mmcblk0p1 /mnt/share vfat defaults,nofail 0 0
EOF

cat > /persist/root/.profile << 'EOF'
[ -r /sd/opt/init.sh ] && . /sd/opt/init.sh
EOF

# Also enable P4 performance mode (2x faster Python/dynamic libs on rev3.2!)
esp32-config performance enable || true

sync
echo "=== DONE: 64 GB SD Card AI-Box ready! ==="
df -h /sd /mnt/share
free -m
