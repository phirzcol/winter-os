#!/usr/bin/env bash
set -euo pipefail

export DEBIAN_FRONTEND=noninteractive
apt-get install -y --no-install-recommends dnsmasq iptables bridge-utils

# Stop stock dnsmasq so it doesn't grab eth0/wlan0 (we run a dedicated br-usb config)
systemctl stop dnsmasq || true

# Persistent br-usb bringup script (10.42.0.1/24 + IP forwarding + NAT)
cat >/usr/local/bin/pi3b-usb-bridge.sh <<'EOF'
#!/usr/bin/env bash
set -u
ACTION="${1:-up}"
IFACE="${2:-}"

ensure_bridge() {
    if ! ip link show br-usb >/dev/null 2>&1; then
        ip link add name br-usb type bridge
        ip link set br-usb stp off
    fi
    ip addr replace 10.42.0.1/24 dev br-usb
    ip link set br-usb up

    # Enable IPv4 forwarding + NAT out eth0/wlan0 so docked P4s still get internet!
    sysctl -w net.ipv4.ip_forward=1 >/dev/null
    iptables -t nat -C POSTROUTING -s 10.42.0.0/24 ! -d 10.42.0.0/24 -j MASQUERADE 2>/dev/null || \
        iptables -t nat -A POSTROUTING -s 10.42.0.0/24 ! -d 10.42.0.0/24 -j MASQUERADE
    iptables -C FORWARD -i br-usb -j ACCEPT 2>/dev/null || \
        iptables -A FORWARD -i br-usb -j ACCEPT
    iptables -C FORWARD -o br-usb -m state --state RELATED,ESTABLISHED -j ACCEPT 2>/dev/null || \
        iptables -A FORWARD -o br-usb -m state --state RELATED,ESTABLISHED -j ACCEPT
}

case "$ACTION" in
    up)
        ensure_bridge
        ;;
    add)
        ensure_bridge
        if [ -n "$IFACE" ] && ip link show "$IFACE" >/dev/null 2>&1; then
            # Tell NetworkManager to leave this USB NCM device alone
            nmcli dev set "$IFACE" managed no 2>/dev/null || true
            ip addr flush dev "$IFACE" 2>/dev/null || true
            ip link set "$IFACE" master br-usb
            ip link set "$IFACE" up
            logger -t pi3b-usb-bridge "Attached USB-NCM interface $IFACE to br-usb (10.42.0.1/24)"
        fi
        ;;
esac
EOF
chmod +x /usr/local/bin/pi3b-usb-bridge.sh

# Dedicated dnsmasq config bound ONLY to br-usb (never touches LAN eth0/wlan0!)
cat >/etc/dnsmasq.d/pi3b-usb.conf <<'EOF'
interface=br-usb
bind-dynamic
dhcp-range=10.42.0.10,10.42.0.50,255.255.255.0,12h
dhcp-option=option:router,10.42.0.1
dhcp-option=option:dns-server,10.42.0.1,1.1.1.1
EOF

# udev rule: any cdc_ncm USB gadget plugged into Pi3B auto-joins br-usb!
cat >/etc/udev/rules.d/99-pi3b-usb-ncm.rules <<'EOF'
ACTION=="add", SUBSYSTEM=="net", DRIVERS=="cdc_ncm", RUN+="/usr/local/bin/pi3b-usb-bridge.sh add %k"
ACTION=="add", SUBSYSTEM=="net", ENV{ID_USB_DRIVER}=="cdc_ncm", RUN+="/usr/local/bin/pi3b-usb-bridge.sh add %k"
EOF

# Systemd unit to create br-usb cleanly at boot before dnsmasq and pcompute-host
cat >/etc/systemd/system/pi3b-usb-bridge.service <<'EOF'
[Unit]
Description=Pi3B-Brain USB-NCM Bridge & NAT (br-usb 10.42.0.1/24)
After=network-online.target
Before=dnsmasq.service pcompute-host.service

[Service]
Type=oneshot
RemainAfterExit=yes
ExecStart=/usr/local/bin/pi3b-usb-bridge.sh up

[Install]
WantedBy=multi-user.target
EOF

# Tell NetworkManager to ignore br-usb and usb* gadgets
mkdir -p /etc/NetworkManager/conf.d
cat >/etc/NetworkManager/conf.d/99-unmanaged-usb-ncm.conf <<'EOF'
[keyfile]
unmanaged-devices=interface-name:br-usb;interface-name:usb*;driver:cdc_ncm
EOF

udevadm control --reload-rules
systemctl daemon-reload
systemctl reload NetworkManager 2>/dev/null || true
systemctl enable --now pi3b-usb-bridge.service
systemctl enable --now dnsmasq.service

echo "=== BR-USB STATUS ==="
ip -4 -br addr show br-usb
systemctl is-active pi3b-usb-bridge dnsmasq
