#!/usr/bin/env bash
set -euo pipefail

PI_USER="${WINTER_PI_USER:-winter}"
VNC_PASS="${WINTER_VNC_PASSWORD:?Set WINTER_VNC_PASSWORD before running finish_vnc_setup.sh}"
USER_HOME="/home/${PI_USER}"
VNC_DIR="$USER_HOME/.config/tigervnc"

# Clean up old root-owned ~/.vnc and create proper ~/.config/tigervnc
rm -rf "$USER_HOME/.vnc"
mkdir -p "$VNC_DIR"
printf '%s\n' "$VNC_PASS" | tigervncpasswd -f > "$VNC_DIR/passwd"
chmod 600 "$VNC_DIR/passwd"
chown -R "${PI_USER}:${PI_USER}" "$USER_HOME/.config"

# Self-contained session runner: Xtigervnc (16-bit + dynamic SetDesktopSize) + PulseAudio TCP :4712 + Openbox
cat >/usr/local/bin/pi3b-vnc-start.sh <<EOF
#!/usr/bin/env bash
set -u
export HOME=${USER_HOME}
export USER=${PI_USER}
export DISPLAY=:1
export XDG_RUNTIME_DIR="/run/user/\$(id -u)"
mkdir -p "\$XDG_RUNTIME_DIR"
chmod 700 "\$XDG_RUNTIME_DIR"

# Clean any stale lock for :1
rm -f /tmp/.X1-lock /tmp/.X11-unix/X1

# Launch 16-bit TigerVNC on port 5900 with dynamic SetDesktopSize + AlwaysShared
/usr/bin/Xtigervnc :1 \\
    -desktop "Pi3B-Brain" \\
    -rfbport 5900 \\
    -geometry 1024x600 \\
    -depth 16 \\
    -SecurityTypes VncAuth \\
    -PasswordFile ${VNC_DIR}/passwd \\
    -AcceptSetDesktopSize=1 \\
    -AlwaysShared \\
    -localhost=0 &
XVNC_PID=\$!

# Wait up to 10s for X socket
for i in \$(seq 1 50); do
    [ -S /tmp/.X11-unix/X1 ] && break
    sleep 0.2
done

# Start PulseAudio with lightweight 16 kHz stereo S16LE TCP stream on port 4712
pulseaudio --kill 2>/dev/null || true
sleep 0.3
pulseaudio --start --exit-idle-time=-1 2>/dev/null || true
sleep 0.5
pactl load-module module-null-sink sink_name=winter_out sink_properties=device.description=WinterSpeaker 2>/dev/null || true
pactl set-default-sink winter_out 2>/dev/null || true
pactl load-module module-simple-protocol-tcp rate=16000 format=s16le channels=2 source=winter_out.monitor port=4712 auth-anonymous=1 2>/dev/null || true

# Clean background + terminal + Openbox
xsetroot -solid "#141c2b" 2>/dev/null || true
(sleep 1; lxterminal --geometry=96x26 &) &
openbox-session &
OB_PID=\$!

trap 'kill "\$OB_PID" "\$XVNC_PID" 2>/dev/null || true' TERM INT
wait "\$XVNC_PID"
EOF
chmod +x /usr/local/bin/pi3b-vnc-start.sh

# Helper to manually switch resolution if needed
cat >/usr/local/bin/vnc-size <<'EOF'
#!/bin/sh
RES="${1:-1024x600}"
DISPLAY=:1 xrandr --fb "$RES" 2>/dev/null || DISPLAY=:1 xrandr -s "$RES"
EOF
chmod +x /usr/local/bin/vnc-size

# Clean Type=simple systemd service (no PIDFile/wrapper issues)
cat >/etc/systemd/system/pi3b-vnc.service <<EOF
[Unit]
Description=Pi3B-Brain Dynamic-Resolution 16-bit VNC + Audio Server (:5900 / :4712)
After=network-online.target

[Service]
Type=simple
User=${PI_USER}
Group=${PI_USER}
ExecStart=/usr/local/bin/pi3b-vnc-start.sh
Restart=on-failure
RestartSec=3

[Install]
WantedBy=multi-user.target
EOF

# Fix ownership & restart pcompute-host so it picks up whisper-cli + piper
chown -R "${PI_USER}:${PI_USER}" /opt/winter-cluster
systemctl daemon-reload
systemctl disable pi3b-firstboot.service 2>/dev/null || true
systemctl disable zramswap.service 2>/dev/null || true
systemctl enable --now pi3b-vnc.service
systemctl restart pcompute-host.service
touch /opt/winter-cluster/.setup_done

sleep 3
echo "=== SERVICES ==="
systemctl is-active pi3b-vnc pcompute-host
echo "=== PORTS ==="
ss -tlnp | grep -E '5900|4712|5000' || true
echo "=== PCOMPUTE LOG ==="
journalctl -u pcompute-host -n 12 --no-pager
echo "=== PULSEAUDIO ==="
sudo -u "${PI_USER}" XDG_RUNTIME_DIR=/run/user/1000 pactl list short sinks || true
sudo -u "${PI_USER}" XDG_RUNTIME_DIR=/run/user/1000 pactl list short modules | grep simple-protocol || true
