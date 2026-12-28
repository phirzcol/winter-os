#!/data/data/com.termux/files/usr/bin/bash
# anbernic_termux_launch.sh — Termux Launcher for Anbernic Handhelds & Linux Laptops
# Connects to WinterVncElvServer (ELV1-Live 60 FPS + 16kHz Mono Audio + Physical Gamepad!)
# OR opens the zero-install Web Viewer, OR compiles the client locally in Termux!

set -e
PC_IP="${1:-192.168.0.169}"
SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ELV_INC="${SCRIPT_DIR}/../../third_party/ELV1/decoder"
BIN="${SCRIPT_DIR}/winter_elv_client"

echo "=============================================="
echo " Winter ELV1-Live + Game Launcher (Termux/Linux)"
echo " Target PC: ${PC_IP} (or Tailscale 100.98.137.20)"
echo "=============================================="
echo "  1) Build & Launch ELV1-Live 60FPS Client (Desktop / YouTube / Stream Perspone-SMO)"
echo "  2) Open Zero-Install Web Viewer in Browser (http://${PC_IP}:5980)"
echo "  3) Install Termux Dependencies (clang, sdl2, termux-x11)"
echo "=============================================="
read -rp "Choose [1-3] (default 1): " CHOICE
CHOICE="${CHOICE:-1}"

if [ "$CHOICE" = "3" ]; then
    pkg update -y
    pkg install -y x11-repo
    pkg install -y clang sdl2 termux-x11-nightly
    echo "Done! Re-run this script and choose 1."
    exit 0
fi

if [ "$CHOICE" = "2" ]; then
    if command -v termux-open-url >/dev/null 2>&1; then
        termux-open-url "http://${PC_IP}:5980"
    elif command -v xdg-open >/dev/null 2>&1; then
        xdg-open "http://${PC_IP}:5980"
    else
        echo "Open http://${PC_IP}:5980 in your browser!"
    fi
    exit 0
fi

if [ ! -x "$BIN" ]; then
    echo "Compiling winter_elv_client with ELV1 decoder..."
    CXX="${CXX:-clang++}"
    command -v "$CXX" >/dev/null 2>&1 || CXX="g++"
    "$CXX" -O3 -std=c++17 -I"$ELV_INC" "${SCRIPT_DIR}/winter_elv_client.cpp" -o "$BIN" $(sdl2-config --cflags --libs) -lpthread
    echo "Built $BIN!"
fi

if [ -n "$TERMUX_VERSION" ] && [ -z "$DISPLAY" ]; then
    export DISPLAY=:0
    echo "Starting termux-x11 on DISPLAY=:0 (open the Termux:X11 Android app!)..."
    termux-x11 :0 >/dev/null 2>&1 &
    sleep 1
fi

echo "Connecting to ${PC_IP}:5910 (L1=Switch Monitor, R1=Fit/Pan, LStick=WASD, RStick=Mouse, A=Click, Select+Start=Exit)..."
exec "$BIN" "$PC_IP" 5910 1280 720
