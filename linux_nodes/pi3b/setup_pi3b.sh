#!/usr/bin/env bash
set -euo pipefail

LOG="/var/log/pi3b-setup.log"
exec >> "$LOG" 2>&1
echo "=== [$(date)] Starting Pi3B-Brain first-boot setup ==="

# Wait for internet connectivity (up to 3 minutes)
for i in $(seq 1 36); do
    if ping -c 1 -W 2 1.1.1.1 >/dev/null 2>&1 || ping -c 1 -W 2 8.8.8.8 >/dev/null 2>&1; then
        echo "[ok] Network online (attempt $i): $(hostname -I)"
        break
    fi
    sleep 5
done

export DEBIAN_FRONTEND=noninteractive

echo "[1/6] Configuring 1 GB zram compressed swap..."
apt-get update -y
apt-get install -y --no-install-recommends \
    zram-tools avahi-daemon python3-numpy \
    git cmake build-essential curl ca-certificates \
    tigervnc-standalone-server tigervnc-common openbox lxterminal pcmanfm \
    x11-xserver-utils xterm pulseaudio pulseaudio-utils

cat >/etc/default/zramswap <<'EOF'
ALGO=lz4
PERCENT=100
PRIORITY=100
EOF
systemctl enable --now zramswap || true
systemctl enable --now avahi-daemon || true

echo "[2/6] Installing Piper ARM64 neural TTS binary..."
mkdir -p /opt/winter-cluster/models /opt/winter-cluster/piper
if [ ! -x /usr/local/bin/piper ]; then
    PIPER_URL="https://github.com/rhasspy/piper/releases/download/2023.11.14-2/piper_linux_aarch64.tar.gz"
    curl -fL "$PIPER_URL" -o /tmp/piper_aarch64.tar.gz
    tar -xzf /tmp/piper_aarch64.tar.gz -C /opt/winter-cluster/
    ln -sf /opt/winter-cluster/piper/piper /usr/local/bin/piper
    rm -f /tmp/piper_aarch64.tar.gz
fi

# Ensure Piper voice model exists (pre-copied from PC, download only if missing)
if [ ! -f /opt/winter-cluster/models/en_US-lessac-low.onnx ]; then
    curl -fL "https://huggingface.co/rhasspy/piper-voices/resolve/main/en/en_US/lessac/low/en_US-lessac-low.onnx" \
        -o /opt/winter-cluster/models/en_US-lessac-low.onnx
fi
if [ ! -f /opt/winter-cluster/models/en_US-lessac-low.onnx.json ]; then
    curl -fL "https://huggingface.co/rhasspy/piper-voices/resolve/main/en/en_US/lessac/low/en_US-lessac-low.onnx.json" \
        -o /opt/winter-cluster/models/en_US-lessac-low.onnx.json
fi

echo "[3/6] Building whisper.cpp (ARM NEON) & downloading tiny.en Q5_1 (~31 MB)..."
if [ ! -x /usr/local/bin/whisper-cli ]; then
    rm -rf /opt/winter-cluster/whisper.cpp
    git clone --depth 1 https://github.com/ggml-org/whisper.cpp.git /opt/winter-cluster/whisper.cpp
    cmake -S /opt/winter-cluster/whisper.cpp -B /opt/winter-cluster/whisper.cpp/build \
        -DCMAKE_BUILD_TYPE=Release -DWHISPER_BUILD_TESTS=OFF -DWHISPER_BUILD_EXAMPLES=ON
    cmake --build /opt/winter-cluster/whisper.cpp/build --target whisper-cli -j 3
    ln -sf /opt/winter-cluster/whisper.cpp/build/bin/whisper-cli /usr/local/bin/whisper-cli
fi

if [ ! -f /opt/winter-cluster/models/ggml-tiny.en-q5_1.bin ]; then
    curl -fL "https://huggingface.co/ggerganov/whisper.cpp/resolve/main/ggml-tiny.en-q5_1.bin" \
        -o /opt/winter-cluster/models/ggml-tiny.en-q5_1.bin
fi
ln -sf /opt/winter-cluster/models/ggml-tiny.en-q5_1.bin /opt/winter-cluster/models/ggml-tiny.en.bin

echo "[4/6] Configuring dynamic-resolution 16-bit TigerVNC + Openbox + PulseAudio TCP..."
PI_USER="${WINTER_PI_USER:-winter}"
VNC_PASS="${WINTER_VNC_PASSWORD:?Set WINTER_VNC_PASSWORD before running setup_pi3b.sh}"
USER_HOME="/home/${PI_USER}"
mkdir -p "$USER_HOME/.vnc"
printf '%s\n' "$VNC_PASS" | vncpasswd -f > "$USER_HOME/.vnc/passwd"
chmod 600 "$USER_HOME/.vnc/passwd"

cat >"$USER_HOME/.vnc/xstartup" <<'EOF'
#!/bin/sh
unset SESSION_MANAGER
unset DBUS_SESSION_BUS_ADDRESS
export XDG_RUNTIME_DIR="/run/user/$(id -u)"
mkdir -p "$XDG_RUNTIME_DIR"
# Start PulseAudio with lightweight 16 kHz PCM TCP stream on port 4712 for Winter/Tessa audio
pulseaudio --start --exit-idle-time=-1 2>/dev/null || true
pactl load-module module-null-sink sink_name=winter_out sink_properties=device.description=WinterSpeaker 2>/dev/null || true
pactl set-default-sink winter_out 2>/dev/null || true
pactl load-module module-simple-protocol-tcp rate=16000 format=s16le channels=2 source=winter_out.monitor port=4712 auth-anonymous=1 2>/dev/null || true
lxterminal &
exec openbox-session
EOF
chmod +x "$USER_HOME/.vnc/xstartup"
chown -R "${PI_USER}:${PI_USER}" "$USER_HOME/.vnc"

# Helper to switch virtual screen to match viewer board (Tessa 800x480, Winter-7 1024x600, Winter-5 1280x720)
cat >/usr/local/bin/vnc-size <<'EOF'
#!/bin/sh
RES="${1:-1024x600}"
DISPLAY=:1 xrandr --fb "$RES" 2>/dev/null || DISPLAY=:1 xrandr -s "$RES"
EOF
chmod +x /usr/local/bin/vnc-size

# Systemd service for TigerVNC on port 5900 (16-bit depth + dynamic SetDesktopSize for viewer!)
cat >/etc/systemd/system/pi3b-vnc.service <<EOF
[Unit]
Description=Pi3B-Brain Dynamic-Resolution VNC Server (port 5900, 16-bit)
After=network-online.target

[Service]
Type=forking
User=${PI_USER}
Group=${PI_USER}
PAMName=login
PIDFile=${USER_HOME}/.vnc/%H:1.pid
ExecStartPre=-/usr/bin/vncserver -kill :1
ExecStart=/usr/bin/vncserver :1 -rfbport 5900 -geometry 1024x600 -depth 16 -localhost no -AcceptSetDesktopSize=1
ExecStop=/usr/bin/vncserver -kill :1
Restart=on-failure
RestartSec=5

[Install]
WantedBy=multi-user.target
EOF

systemctl daemon-reload
systemctl enable --now pi3b-vnc.service || true

echo "[5/6] Restarting pcompute-host.service with Whisper + Piper enabled..."
chown -R "${PI_USER}:${PI_USER}" /opt/winter-cluster
systemctl restart pcompute-host.service || true

echo "[6/6] Disabling one-shot first-boot service..."
systemctl disable pi3b-firstboot.service || true
touch /opt/winter-cluster/.setup_done
echo "=== [$(date)] Pi3B-Brain setup COMPLETE! IP: $(hostname -I) ==="
