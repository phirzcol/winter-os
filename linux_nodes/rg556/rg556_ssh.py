#!/usr/bin/env python3
"""rg556_ssh.py — PTY SSH helper for Anbernic RG556 Termux (port 8022)."""
import os, pty, select, sys, time

host = sys.argv[1]
cmd = sys.argv[2]
pw = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("RG556_PASSWORD", "")
if not pw:
    sys.exit("Usage: rg556_ssh.py <user@host> <cmd> [password] [timeout] (or set RG556_PASSWORD)")
timeout = float(sys.argv[4]) if len(sys.argv) > 4 else 120.0

pid, fd = pty.fork()
if pid == 0:
    os.execvp("ssh", ["ssh", "-p", "8022", "-o", "StrictHostKeyChecking=no",
                      "-o", "UserKnownHostsFile=/dev/null",
                      "-o", "PubkeyAuthentication=no",
                      host, cmd])

out = b""
sent = False
t0 = time.time()
while time.time() - t0 < timeout:
    r, _, _ = select.select([fd], [], [], 0.5)
    if not r:
        if os.waitpid(pid, os.WNOHANG)[0]:
            break
        continue
    try:
        d = os.read(fd, 4096)
    except OSError:
        break
    if not d:
        break
    sys.stdout.buffer.write(d)
    sys.stdout.buffer.flush()
    out += d
    if not sent and b"password:" in out[-80:].lower():
        os.write(fd, (pw + "\n").encode())
        sent = True
try:
    _, st = os.waitpid(pid, 0)
    sys.exit(os.waitstatus_to_exitcode(st))
except ChildProcessError:
    pass
