"""Tiny QMP client for the QEMU test VM. Claude, 2026-11-26.

python qmp.py shot out.png          # screendump (PNG)
python qmp.py hmp "info registers"  # any HMP monitor command
python qmp.py quit
"""
import json, socket, sys

PORT = 4444


def qmp(cmd, args=None, port=PORT):
    s = socket.create_connection(("127.0.0.1", port), timeout=20)
    f = s.makefile("rwb")
    json.loads(f.readline())
    def send(c, a=None):
        m = {"execute": c}
        if a:
            m["arguments"] = a
        f.write(json.dumps(m).encode() + b"\n"); f.flush()
        while True:
            r = json.loads(f.readline())
            if "return" in r or "error" in r:
                return r
    send("qmp_capabilities")
    r = send(cmd, args)
    s.close()
    return r


def main():
    global PORT
    a = sys.argv[1:]
    if a and a[0].startswith("--inst="):
        PORT = 4444 + int(a[0].split("=")[1]); a = a[1:]
    if a[0] == "shot":
        r = qmp("screendump", {"filename": a[1], "format": "png"}, port=PORT)
    elif a[0] == "hmp":
        r = qmp("human-monitor-command", {"command-line": " ".join(a[1:])}, port=PORT)
        if "return" in r:
            sys.stdout.write(r["return"]); return
    else:
        r = qmp(a[0], port=PORT)
    print(json.dumps(r))


if __name__ == "__main__":
    main()

