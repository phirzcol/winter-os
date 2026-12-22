#!/usr/bin/env bash
set -euo pipefail

WORK="/mnt/e/papp_work/pi3b_brain"
SRC_XZ="$WORK/raspios_lite_arm64.img.xz"
IMG="$WORK/pi3b-brain.img"
WIFI_SRC="$WORK/wifi_src.txt"
HOST_PY="/mnt/e/papp_work/winter_p4_launcher/tools/pcompute_host.py"
MODELS_SRC="/mnt/e/papp_work/winter_p4_launcher/tools/models"

if [ ! -f "$IMG" ] || [ "$(stat -c%s "$IMG")" -lt 2000000000 ]; then
    echo "[1/5] Decompressing Raspberry Pi OS 64-bit Lite image..."
    rm -f "$IMG"
    xz -dc "$SRC_XZ" > "$IMG"
else
    echo "[1/5] Reusing existing decompressed image..."
fi
ls -lh "$IMG"

# Parse SSID and password from wifi_src.txt without echoing the password
WIFI_SSID="$(grep -E '^ssid=' "$WIFI_SRC" | head -n1 | cut -d= -f2- | tr -d '\r\n')"
WIFI_PSK="$(grep -E '^password=' "$WIFI_SRC" | head -n1 | cut -d= -f2- | tr -d '\r\n')"
if [ -z "$WIFI_SSID" ] || [ -z "$WIFI_PSK" ]; then
    echo "ERROR: Could not parse ssid/password from $WIFI_SRC" >&2
    exit 1
fi
echo "[ok] Parsed Wi-Fi SSID: $WIFI_SSID"

# Inspect partition offsets (512-byte sectors)
PART_INFO="$(fdisk -l "$IMG")"
echo "$PART_INFO"
P1_START="$(echo "$PART_INFO" | awk '/\.img1[[:space:]]/ {print $2}')"
P2_START="$(echo "$PART_INFO" | awk '/\.img2[[:space:]]/ {print $2}')"
P1_OFF=$((P1_START * 512))
P2_OFF=$((P2_START * 512))
P1_SECTORS="$(echo "$PART_INFO" | awk '/\.img1[[:space:]]/ {print $4}')"
P1_LIMIT=$((P1_SECTORS * 512))
echo "[ok] Partition offsets: bootfs=$P1_OFF (limit=$P1_LIMIT) rootfs=$P2_OFF"

MNT_BOOT="/tmp/pi_boot"
MNT_ROOT="/tmp/pi_root"
mkdir -p "$MNT_BOOT" "$MNT_ROOT"

cleanup() {
    sync || true
    umount "$MNT_BOOT" 2>/dev/null || true
    umount "$MNT_ROOT" 2>/dev/null || true
}
trap cleanup EXIT

mount -o loop,offset="$P1_OFF",sizelimit="$P1_LIMIT" "$IMG" "$MNT_BOOT"

PI_USER="${WINTER_PI_USER:-winter}"
PI_PASS="${WINTER_PI_PASSWORD:?Set WINTER_PI_PASSWORD before running bake_pi3b_image.sh}"
echo "[2/5] Configuring bootfs (SSH, ${PI_USER} user, US Wi-Fi regdom)..."
touch "$MNT_BOOT/ssh"
HASH="$(openssl passwd -6 "$PI_PASS")"
printf '%s:%s\n' "$PI_USER" "$HASH" > "$MNT_BOOT/userconf.txt"

# Ensure US Wi-Fi regulatory domain on kernel cmdline so wlan0 is unblocked on boot
if [ -f "$MNT_BOOT/cmdline.txt" ]; then
    if ! grep -q 'cfg80211.ieee80211_regdom=' "$MNT_BOOT/cmdline.txt"; then
        sed -i 's/$/ cfg80211.ieee80211_regdom=US/' "$MNT_BOOT/cmdline.txt"
    fi
fi
ls -la "$MNT_BOOT/ssh" "$MNT_BOOT/userconf.txt"
sync
umount "$MNT_BOOT"

mount -o loop,offset="$P2_OFF" "$IMG" "$MNT_ROOT"

echo "[3/5] Configuring rootfs (hostname pi3b-brain, NetworkManager Wi-Fi, rfkill unblock)..."
printf 'pi3b-brain\n' > "$MNT_ROOT/etc/hostname"
if grep -q '127\.0\.1\.1' "$MNT_ROOT/etc/hosts"; then
    sed -i 's/^127\.0\.1\.1.*/127.0.1.1\tpi3b-brain/' "$MNT_ROOT/etc/hosts"
else
    printf '127.0.1.1\tpi3b-brain\n' >> "$MNT_ROOT/etc/hosts"
fi

# Unblock rfkill state if pre-seeded
mkdir -p "$MNT_ROOT/var/lib/systemd/rfkill"
for f in "$MNT_ROOT"/var/lib/systemd/rfkill/*wlan*; do
    [ -e "$f" ] && printf '0\n' > "$f"
done

# Pre-configure NetworkManager Wi-Fi connection (Bookworm/Trixie native)
NM_DIR="$MNT_ROOT/etc/NetworkManager/system-connections"
mkdir -p "$NM_DIR"
UUID="$(cat /proc/sys/kernel/random/uuid)"
cat >"$NM_DIR/winter-wifi.nmconnection" <<EOF
[connection]
id=winter-wifi
uuid=$UUID
type=wifi
autoconnect=true
autoconnect-priority=10

[wifi]
mode=infrastructure
ssid=$WIFI_SSID

[wifi-security]
key-mgmt=wpa-psk
psk=$WIFI_PSK

[ipv4]
method=auto

[ipv6]
method=auto
EOF
chmod 600 "$NM_DIR/winter-wifi.nmconnection"
chown 0:0 "$NM_DIR/winter-wifi.nmconnection"

echo "[4/5] Pre-staging Winter Cluster host (pcompute_host.py + Piper voice model + services)..."
mkdir -p "$MNT_ROOT/opt/winter-cluster/models"
cp "$HOST_PY" "$MNT_ROOT/opt/winter-cluster/pcompute_host.py"
cp "$WORK/setup_pi3b.sh" "$MNT_ROOT/opt/winter-cluster/setup_pi3b.sh"
chmod +x "$MNT_ROOT/opt/winter-cluster/setup_pi3b.sh"
if [ -f "$MODELS_SRC/en_US-lessac-low.onnx" ]; then
    cp "$MODELS_SRC/en_US-lessac-low.onnx" "$MNT_ROOT/opt/winter-cluster/models/"
    cp "$MODELS_SRC/en_US-lessac-low.onnx.json" "$MNT_ROOT/opt/winter-cluster/models/"
    echo "[ok] Pre-copied Piper en_US-lessac-low ONNX model into image!"
fi

# Service 1: pcompute-host.service — immediately broadcasts Pi3B-Brain IP on UDP :5001!
cat >"$MNT_ROOT/etc/systemd/system/pcompute-host.service" <<'EOF'
[Unit]
Description=Winter/Tessa Hybrid Cluster Compute & Voice Host (Pi3B-Brain)
After=network-online.target
Wants=network-online.target

[Service]
Type=simple
WorkingDirectory=/opt/winter-cluster
ExecStart=/usr/bin/python3 -u /opt/winter-cluster/pcompute_host.py --name Pi3B-Brain
Restart=always
RestartSec=5

[Install]
WantedBy=multi-user.target
EOF

# Service 2: pi3b-firstboot.service — installs zram, whisper.cpp NEON, piper, dynamic TigerVNC
cat >"$MNT_ROOT/etc/systemd/system/pi3b-firstboot.service" <<'EOF'
[Unit]
Description=Pi3B-Brain One-Time First-Boot Voice AI & VNC Setup
After=network-online.target userconfig.service
Wants=network-online.target
ConditionPathExists=!/opt/winter-cluster/.setup_done

[Service]
Type=oneshot
ExecStart=/opt/winter-cluster/setup_pi3b.sh
TimeoutStartSec=1800

[Install]
WantedBy=multi-user.target
EOF

ln -sf /etc/systemd/system/pcompute-host.service "$MNT_ROOT/etc/systemd/system/multi-user.target.wants/pcompute-host.service"
ln -sf /etc/systemd/system/pi3b-firstboot.service "$MNT_ROOT/etc/systemd/system/multi-user.target.wants/pi3b-firstboot.service"

echo "[5/5] Verifying injected rootfs files..."
ls -la "$NM_DIR/winter-wifi.nmconnection" \
    "$MNT_ROOT/opt/winter-cluster/pcompute_host.py" \
    "$MNT_ROOT/opt/winter-cluster/setup_pi3b.sh" \
    "$MNT_ROOT/opt/winter-cluster/models/"
sync
umount "$MNT_ROOT"
echo "=== pi3b-brain.img baked cleanly! ==="
