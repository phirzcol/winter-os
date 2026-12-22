#!/usr/bin/env bash
# install_linux_node.sh — One-command cluster bootstrapper for:
#   - Orange Pi Zero 2W / Zero 3 (monthly expansion nodes)
#   - Raspberry Pi 3B / 4 / 5
#   - Chromebook Linux (Crostini) / x86_64 Linux
#   - Anbernic RG556 (Android Termux: run without sudo!)
#
# Usage:
#   bash install_linux_node.sh --name OPi-Zero-1 --roles voice,llm,storage
set -euo pipefail

NODE_NAME="${HOSTNAME:-Linux-Node}"
ROLES="storage"
LLM_URL=""

while [[ $# -gt 0 ]]; do
    case "$1" in
        --name) NODE_NAME="$2"; shift 2 ;;
        --roles) ROLES="$2"; shift 2 ;;
        --llm-url) LLM_URL="$2"; shift 2 ;;
        *) shift ;;
    esac
done

IS_TERMUX=0
if [[ -n "${PREFIX:-}" && "$PREFIX" == *"com.termux"* ]]; then
    IS_TERMUX=1
fi

echo "=== Winter/Tessa Linux Cluster Node Bootstrap ==="
echo "  Node Name : $NODE_NAME"
echo "  Roles     : $ROLES"
echo "  Termux    : $IS_TERMUX"

if [[ $IS_TERMUX -eq 1 ]]; then
    pkg update -y
    pkg install -y python git clang cmake make
    INSTALL_DIR="$HOME/winter-cluster"
else
    sudo apt-get update -qq
    sudo apt-get install -y -qq python3 python3-pip git build-essential cmake
    INSTALL_DIR="/opt/winter-cluster"
    sudo mkdir -p "$INSTALL_DIR/personas" "$INSTALL_DIR/cluster_data"
    sudo chown -R "$USER:$USER" "$INSTALL_DIR"
fi

mkdir -p "$INSTALL_DIR/personas" "$INSTALL_DIR/cluster_data"
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
for f in pcompute_host.py cluster_brain.py papp_dev.py; do
    [[ -f "$SCRIPT_DIR/$f" ]] && cp "$SCRIPT_DIR/$f" "$INSTALL_DIR/$f"
done
if [[ -d "$SCRIPT_DIR/personas" ]]; then
    cp "$SCRIPT_DIR/personas/"*.json "$INSTALL_DIR/personas/" 2>/dev/null || true
fi

if [[ $IS_TERMUX -eq 1 ]]; then
    cat > "$INSTALL_DIR/start_node.sh" << EOF
#!/data/data/com.termux/files/usr/bin/bash
export WINTER_DATA_DIR="$INSTALL_DIR/cluster_data"
export WINTER_LLM_URL="$LLM_URL"
exec python3 -u "$INSTALL_DIR/pcompute_host.py" --name "$NODE_NAME" --roles "$ROLES"
EOF
    chmod +x "$INSTALL_DIR/start_node.sh"
    echo "Done! Start your Termux node anytime with: $INSTALL_DIR/start_node.sh"
else
    cat << EOF | sudo tee /etc/systemd/system/pcompute-host.service >/dev/null
[Unit]
Description=Winter/Tessa Cluster Node ($NODE_NAME)
After=network-online.target
Wants=network-online.target

[Service]
Type=simple
User=$USER
WorkingDirectory=$INSTALL_DIR
Environment=WINTER_DATA_DIR=$INSTALL_DIR/cluster_data
Environment=WINTER_LLM_URL=$LLM_URL
ExecStart=/usr/bin/python3 -u $INSTALL_DIR/pcompute_host.py --name $NODE_NAME --roles $ROLES
Restart=always
RestartSec=3

[Install]
WantedBy=multi-user.target
EOF
    sudo systemctl daemon-reload
    sudo systemctl enable --now pcompute-host.service
    echo "Done! Service pcompute-host.service active for $NODE_NAME."
fi
