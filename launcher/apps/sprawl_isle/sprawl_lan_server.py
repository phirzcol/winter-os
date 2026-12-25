#!/usr/bin/env python3
"""
sprawl_lan_server.py — Optional Headless PC/Raspberry Pi LAN Lobby Server for Sprawl Isle.
Note: You do NOT need this script to play multiplayer! Any PC Launcher or ESP32-P4 can host
directly from the in-game LAN Lobby. Run this script only if you want a dedicated always-on
4-player LAN room on your home Wi-Fi (UDP port 41942).
"""
import socket
import struct
import time

PORT = 41942
MAGIC = 0x5350574C
PKT_FMT = "<IBBBBHHffffBBBB I16s64s".replace(" ", "")
PKT_SIZE = struct.calcsize(PKT_FMT)

PKT_DISCOVER, PKT_BEACON, PKT_JOIN, PKT_WELCOME = 1, 2, 3, 4
PKT_STATE, PKT_CHAT, PKT_MISSION, PKT_LEAVE, PKT_HIT, PKT_WORLD, PKT_SENSE, PKT_XP, PKT_READ = 5, 6, 7, 8, 9, 10, 11, 12, 13


def make_pkt(ptype, slot=0, flags=0, name="LAN Server", text="", x=132.0, y=0.4, z=60.0):
    nb = name.encode("utf-8")[:15].ljust(16, b"\x00")
    tb = text.encode("utf-8")[:63].ljust(64, b"\x00")
    return struct.pack(PKT_FMT, MAGIC, ptype, slot, 0, flags, 100, 100, x, y, z, 0.0, 0, 0, 0, 0, 0, nb, tb)


def main():
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
    sock.bind(("0.0.0.0", PORT))
    sock.settimeout(0.25)

    clients = {}  # slot (0..3) -> {"addr": (ip, port), "name": str, "seen": float}
    last_beacon = 0.0
    print(f"[Sprawl Isle LAN Server] Listening on UDP :{PORT} (up to 8 cross-play P4/S31/PC/AI players)...")

    while True:
        now = time.time()
        # Expire disconnected peers
        for s in list(clients.keys()):
            if now - clients[s]["seen"] > 10.0:
                print(f"[-] Slot P{s+1} ({clients[s]['name']}) timed out")
                del clients[s]

        # Periodic LAN discovery beacon
        if now - last_beacon >= 1.0:
            last_beacon = now
            try:
                sock.sendto(make_pkt(PKT_BEACON, 0, len(clients), "Sprawl LAN Hub"), ("255.255.255.255", PORT))
            except OSError:
                pass

        try:
            data, addr = sock.recvfrom(512)
        except socket.timeout:
            continue
        except OSError:
            continue

        if len(data) < PKT_SIZE:
            continue
        fields = struct.unpack(PKT_FMT, data[:PKT_SIZE])
        magic, ptype, slot = fields[0], fields[1], fields[2]
        if magic != MAGIC:
            continue
        name = fields[16].split(b"\x00", 1)[0].decode("utf-8", errors="ignore") or "Player"

        if ptype == PKT_DISCOVER:
            sock.sendto(make_pkt(PKT_BEACON, 0, len(clients), "Sprawl LAN Hub"), addr)
        elif ptype == PKT_JOIN:
            uid = fields[15]
            found = next((s for s, c in clients.items() if (uid and c.get("uid") == uid) or c["addr"] == addr), None)
            if found is None:
                found = next((s for s in range(8) if s not in clients), None)
            if found is not None:
                clients[found] = {"addr": addr, "name": name, "uid": uid, "seen": now}
                print(f"[+] P{found+1} {name} joined from {addr[0]}:{addr[1]} ({len(clients)}/8)")
                sock.sendto(make_pkt(PKT_WELCOME, found, len(clients), "Sprawl LAN Hub"), addr)
        elif ptype in (PKT_STATE, PKT_CHAT, PKT_MISSION, PKT_HIT, PKT_WORLD, PKT_SENSE, PKT_XP, PKT_READ):
            if slot in clients:
                clients[slot]["seen"] = now
                clients[slot]["addr"] = addr
            for s, c in clients.items():
                if s != slot:
                    try:
                        sock.sendto(data[:PKT_SIZE], c["addr"])
                    except OSError:
                        pass
        elif ptype == PKT_LEAVE and slot in clients:
            print(f"[-] P{slot+1} {clients[slot]['name']} left")
            del clients[slot]


if __name__ == "__main__":
    main()
