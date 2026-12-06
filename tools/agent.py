r"""Host client for the guest live agent w7agent.exe (COM2 -> tcp 127.0.0.1:6666+Inst). Claude, 2026-12-02.
  python -I agent.py [-i N] [-t SEC] <command ...>      one command, prints the reply, exit code = guest result
  python -I agent.py [-i N]                              interactive prompt (events from 'watch on' shown live)
Guest commands: ping | ps | mods <pid> | threads <pid> | kill <pid> [code] | exec <timeout_s> <cmdline> |
  run <cmdline> | runsys <cmdline> | dump <pid> <guestpath> [type] | desk | watch on|off | get/put (below)
Host-side helpers:
  put <localfile> <guestpath>      upload (base64 over the serial line)
  get <guestpath> <localfile>      download
  x <cmdline>                      = exec 60 cmd /c <cmdline>   (reg, sc, tasklist, dir, type ...)
  selfupdate [exe]                 upload compat\w7fwd\out\w7agent.exe and restart the agent service in place
  wait <seconds>                   (interactive/one-shot) just print watch events for that long
Guest console output arrives in the ANSI code page (cp1254 on the Turkish base: 0xFE = 's-cedilla'); printed decoded.
"""
import base64, os, socket, sys, time

ENC = 'cp1254'


class Agent:
    def __init__(self, inst=1, timeout=120):
        self.s = socket.create_connection(('127.0.0.1', 6666 + inst), timeout=10)
        self.s.settimeout(0.5)
        self.buf = b''
        self.timeout = timeout

    def send(self, line):
        self.s.sendall(line.encode(ENC, 'replace') + b'\r\n')

    def lines(self, until):
        """yield decoded lines until `until` seconds pass with nothing; raises TimeoutError"""
        last = time.time()
        while True:
            while b'\n' in self.buf:
                l, self.buf = self.buf.split(b'\n', 1)
                last = time.time()
                yield l.rstrip(b'\r').decode(ENC, 'replace')
            try:
                d = self.s.recv(65536)
                if not d:
                    raise ConnectionError('agent connection closed')
                self.buf += d
            except socket.timeout:
                if until is not None and time.time() - last > until:
                    raise TimeoutError('no reply from the guest agent for %d s' % until)

    def reply(self, out=print, raw=None):
        for l in self.lines(self.timeout):
            if l.startswith('@@END '):
                return int(l[6:])
            if l.startswith('@@HELLO'):
                continue
            if raw is not None and not l.startswith('@@EVT'):
                raw.append(l)
            else:
                out(l)

    def cmd(self, line, out=print):
        self.send(line)
        return self.reply(out)

    def get(self, gpath, lpath):
        self.send('get ' + gpath)
        raw = []
        rc = self.reply(raw=raw)
        if rc:
            print('get failed: %d' % rc); return rc
        data = base64.b64decode(''.join(l for l in raw if not l.startswith('@@')))
        open(lpath, 'wb').write(data)
        print('%s -> %s (%d bytes)' % (gpath, lpath, len(data)))
        return 0

    def put(self, lpath, gpath):
        data = open(lpath, 'rb').read()
        self.send('put "%s" %d' % (gpath, len(data)))
        for l in self.lines(self.timeout):
            if l.startswith('@@READY'):
                ack = 'ack' in l
                break
            if l.startswith('@@END'):
                print(l); return int(l[6:])
        t0 = time.time()
        self.s.settimeout(60)            # QEMU reads the socket only as fast as the guest UART drains (backpressure)
        for i in range(0, len(data), 57 * 16):
            self.s.sendall(base64.b64encode(data[i:i + 57 * 16]) + b'\r\n')
            if ack:                      # N19a: one line in flight - the guest serial driver drops bytes when the agent lags
                self.s.settimeout(0.5)
                for l in self.lines(30):
                    if l == '@@A':
                        break
                self.s.settimeout(60)
            else:                        # older agent: throttle to ~12 KB/s
                time.sleep(0.1)
        self.s.sendall(b'.\r\n')
        self.s.settimeout(0.5)
        rc = self.reply()
        print('%d bytes in %.1f s' % (len(data), time.time() - t0))
        return rc

    def events(self, secs):
        end = time.time() + secs
        while time.time() < end:
            try:
                for l in self.lines(max(0.1, end - time.time())):
                    print(l)
                    if time.time() > end:
                        break
            except TimeoutError:
                break


def run_line(a, line):
    line = line.lstrip('﻿')          # PowerShell pipes a BOM in front of stdin
    w = line.split(None, 2)
    if not w:
        return 0
    c = w[0].lower()
    if c == 'put' and len(w) == 3:
        return a.put(w[1], w[2])
    if c == 'get' and len(w) == 3:
        return a.get(w[1], w[2])
    if c == 'x':
        return a.cmd('exec 60 cmd /c ' + line.split(None, 1)[1])
    if c == 'selfupdate':   # push a rebuilt agent and restart the service, VM keeps running
        exe = w[1] if len(w) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'compat', 'w7fwd', 'out', 'w7agent.exe')
        rc = a.put(exe, r'C:\Windows\Temp\w7agent.new')
        if rc:
            return rc
        a.cmd('exec 5 cmd /c start "" /b cmd /c "ping -n 2 127.0.0.1 >nul & sc stop w7agent & ping -n 3 127.0.0.1 >nul'
              r' & copy /y C:\Windows\Temp\w7agent.new C:\Windows\System32\w7agent.exe & sc start w7agent"')
        print('agent restarting; reconnect in a few seconds')
        return 0
    if c == 'wait':
        a.events(float(w[1]) if len(w) > 1 else 10); return 0
    return a.cmd(line)


def main():
    sys.stdout.reconfigure(errors='replace', **({} if sys.stdout.isatty() else {'encoding': 'utf-8'}))   # pipes: PowerShell reads UTF-8
    args, inst, tmo = sys.argv[1:], 1, 120
    while args and args[0] in ('-i', '-t'):
        if args[0] == '-i': inst = int(args[1])
        else: tmo = int(args[1])
        args = args[2:]
    a = Agent(inst, tmo)
    if args:
        sys.exit(run_line(a, ' '.join(args)) & 0xff)
    if not sys.stdin.isatty():
        sys.stdin.reconfigure(encoding='utf-8-sig')   # piped scripts (PowerShell adds a BOM)
    print('w7agent console (inst %d). quit to exit.' % inst)
    while True:
        try:
            line = input('w7> ')
        except EOFError:
            break
        if line.strip() in ('quit', 'exit'):
            break
        try:
            rc = run_line(a, line)
            if rc:
                print('[rc %d]' % rc)
        except TimeoutError as e:
            print(e)


if __name__ == '__main__':
    main()
