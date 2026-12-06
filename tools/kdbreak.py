r"""Break into a running kd session (kd started by kdhost.ps1 with a hidden console and a pipe stdin).
Claude, 2026-12-03 (N18 Faz D.2). python -I tools/kdbreak.py <kd pid>
Attaches to kd's console and sends CTRL_C (= kd breakin); this helper ignores the event itself.
Queue the commands first in kdlogs\kdin<N>.txt (kdhost pipes them to kd), then break in."""
import ctypes as C, sys
k = C.WinDLL('kernel32', use_last_error=True)
pid = int(sys.argv[1])
k.FreeConsole()
if not k.AttachConsole(pid):
    sys.exit('AttachConsole failed %d' % C.get_last_error())
k.SetConsoleCtrlHandler(None, True)
ok = k.GenerateConsoleCtrlEvent(0, 0)
k.FreeConsole()
sys.exit(0 if ok else 1)
