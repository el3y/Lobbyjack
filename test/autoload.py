#!/usr/bin/env python3
"""Tests which plugin each game gets, and the request against a stand-in that reads it as nexHEN does.
SPDX-License-Identifier: GPL-3.0-or-later"""
import os, socket, struct, subprocess, sys, threading
exe = os.path.dirname(os.path.abspath(__file__)) + '/autoload'; ok = bad = 0
def check(n, c, i=''):
    global ok, bad; ok += bool(c); bad += not c; print(('PASS ' if c else 'FAIL ') + n + (f'   [{i}]' if i != '' else ''))
run = lambda *a: subprocess.run([exe, *map(str, a)], capture_output=True, text=True).stdout.strip()
print('\n-- plugins with games')
for name, want in {'Call of Duty: Ghosts': 'CoD-x.sprx', 'Call of Duty(R): Ghosts': 'CoD-x.sprx', 'Call of Duty: Advanced Warfare': 'CoD-x.sprx', 'Call of Duty: Black Ops': 'DeadOps.sprx', 'Call of Duty: Black Ops II': 'DeadOps.sprx', 'CALL OF DUTY BLACK OPS 2': 'DeadOps.sprx',
                   'Call of Duty: Black Ops III': 'CoD-x.sprx', 'Call of Duty: Black Ops 4': '-', 'Call of Duty: Black Ops Cold War': '-', 'Call of Duty: Black Ops 6': '-', 'Call of Duty: Infinite Warfare': '-', 'Ghosts of Somewhere': '-', '': '-', 'x' * 500: '-'}.items():
    got = run('name', name); check(f'{name[:40] or "(no name)"} gets {want}', got == want, got)
seen = []
def serve(reply):
    s = socket.socket(); s.bind(('127.0.0.1', 0)); s.listen(1)
    def go():
        c, _ = s.accept(); d = b''
        def need(n):
            nonlocal d
            while len(d) < n: d += c.recv(4096)
            a, d = d[:n], d[n:]; return a
        out = [struct.unpack('>I', need(4))[0]]
        for _ in range(4):
            t = need(1)[0]; out.append(struct.unpack('>i', need(4))[0] if t == 0 else need(1)[0] == 1 if t == 2 else need(struct.unpack('>I', need(4))[0]).decode())
        seen.append(out); c.sendall(reply); c.close()
    threading.Thread(target=go, daemon=True).start(); return s.getsockname()[1]
r = run(serve(struct.pack('>I', 0) + b'1'), 'DeadOps.sprx', 'CUSA12345'); check('nexHEN is asked to load it with that game only', r == '0' and seen[-1] == [5, -1, 'DeadOps.sprx', True, 'CUSA12345'], seen[-1])
r = run(serve(struct.pack('>I', 1) + b'Plugin not found'), 'DeadOps.sprx', 'CUSA12345'); check('a missing plugin is reported', r == '1 Plugin not found', r)
r = run(1, 'DeadOps.sprx', 'CUSA12345'); check('no nexHEN is reported', r.startswith('-1'), r)
print(f'\n{ok} passed, {bad} failed'); sys.exit(bad > 0)
