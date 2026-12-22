import os, pty, select, sys, time

host = sys.argv[1]
cmd = sys.argv[2]
pw = sys.argv[3] if len(sys.argv) > 3 else os.environ.get("WINTER_PI_PASSWORD", "")
if not pw:
    sys.exit("Usage: pi_ssh.py <user@host> <cmd> [password] [timeout] (or set WINTER_PI_PASSWORD)")
timeout = float(sys.argv[4]) if len(sys.argv) > 4 else 25.0

pid, fd = pty.fork()
if pid == 0:
    os.execvp("ssh", [
        "ssh", "-tt", "-o", "StrictHostKeyChecking=no",
        "-o", "UserKnownHostsFile=/dev/null",
        "-o", "ConnectTimeout=8", host, cmd
    ])

out = b""
sent_ssh = False
sent_sudo = False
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
    out += d
    tail = out[-120:].lower()
    if not sent_ssh and b"password:" in tail and b"[sudo]" not in tail:
        os.write(fd, (pw + "\n").encode())
        sent_ssh = True
    elif not sent_sudo and b"[sudo] password" in tail:
        os.write(fd, (pw + "\n").encode())
        sent_sudo = True

print(out.decode("utf-8", "replace"))
