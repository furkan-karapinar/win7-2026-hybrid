"""N17j: drive the guest UI over QMP. Claude, 2026-11-30.
usage: python -I tools/qmp_ui.py <qmp_port> <cmd> [...]
  shot <file.png>                 screendump
  click <x> <y> [right]           absolute mouse move (1024x768 screen) + click
  key <qcode> [qcode...]          press keys together (e.g. key meta_l ; key ctrl esc)
  sleep <sec>
Commands can be chained with ' ; ' as separate argv items: shot a.png ; click 20 750 ; sleep 3 ; shot b.png
"""
import os, sys, time
sys.path.insert(0, __file__.rsplit('\\', 1)[0])
from qmp_threads import Qmp

W, H = 1024, 768
m = Qmp(int(sys.argv[1]))
cmds, cur = [], []
for a in sys.argv[2:]:
    if a == ';':
        cmds.append(cur); cur = []
    else:
        cur.append(a)
if cur:
    cmds.append(cur)


def ev(events):
    m.cmd({'execute': 'input-send-event', 'arguments': {'events': events}})


for c in cmds:
    op = c[0]
    if op == 'shot':
        m.cmd({'execute': 'screendump', 'arguments': {'filename': os.path.abspath(c[1]), 'format': 'png'}})
        print('shot', c[1], flush=True)
    elif op == 'click':
        x, y = int(c[1]), int(c[2]); btn = 'right' if len(c) > 3 and c[3] == 'right' else 'left'
        ev([{'type': 'abs', 'data': {'axis': 'x', 'value': x * 32767 // (W - 1)}},
            {'type': 'abs', 'data': {'axis': 'y', 'value': y * 32767 // (H - 1)}}])
        time.sleep(0.3)
        ev([{'type': 'btn', 'data': {'down': True, 'button': btn}}]); time.sleep(0.15)
        ev([{'type': 'btn', 'data': {'down': False, 'button': btn}}])
        print('click', x, y, btn, flush=True)
    elif op == 'move':
        x, y = int(c[1]), int(c[2])
        ev([{'type': 'abs', 'data': {'axis': 'x', 'value': x * 32767 // (W - 1)}},
            {'type': 'abs', 'data': {'axis': 'y', 'value': y * 32767 // (H - 1)}}])
    elif op == 'key':
        m.cmd({'execute': 'send-key', 'arguments': {'keys': [{'type': 'qcode', 'data': k} for k in c[1:]], 'hold-time': 150}})
        print('key', c[1:], flush=True)
    elif op == 'sleep':
        time.sleep(float(c[1]))
