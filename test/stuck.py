#!/usr/bin/env python3
"""A stuck Lobbyjack holds the menu port and never answers (what a game crashing mid-session can
leave behind). The program must still push a fresh payload quickly instead of sitting on
"Starting" behind connect() calls that never finish. SPDX-License-Identifier: GPL-3.0-or-later"""
import os, socket, subprocess, sys, tempfile, threading, time
here = os.path.dirname(os.path.abspath(__file__)); tmp = tempfile.mkdtemp(); ok = bad = 0
import atexit, shutil; atexit.register(shutil.rmtree, tmp, True)  # each run used to leave its folder (300 MB of screenshots for the app test) in /tmp
def check(n, c, i=''):
    global ok, bad; ok += bool(c); bad += not c; print(('PASS ' if c else 'FAIL ') + n + (f'   [{i}]' if i != '' else ''), flush=True)
# the stuck copy: listening, queue of one, never accepts; filled so new calls hang
stuck = socket.socket(); stuck.bind(('127.0.0.1', 0)); stuck.listen(0); port = stuck.getsockname()[1]; fill = []
for _ in range(4):
    c = socket.socket(); c.setblocking(False)
    try: c.connect(('127.0.0.1', port))
    except BlockingIOError: pass
    fill.append(c)
time.sleep(.3)
L = socket.socket(); L.bind(('127.0.0.1', 0)); L.listen(4); sent = []
def loader():
    while 1:
        c = L.accept()[0]; d = b''
        while (k := c.recv(65536)): d += k
        sent.append((time.time(), d))
threading.Thread(target=loader, daemon=True).start()
assets = tmp + '/assets'; os.makedirs(assets); open(assets + '/art.bin', 'wb').write(open(here + '/../app/assets/art.bin', 'rb').read()); open(assets + '/lanparty-ps5.elf', 'wb').write(b'PAYLOAD')
t0 = time.time(); a = subprocess.Popen([here + '/app'], env={**os.environ, 'APP_ASSETS': assets, 'APP_MENU': str(port), 'APP_LOADER': str(L.getsockname()[1])}, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
e = time.time() + 30
while time.time() < e and not sent: time.sleep(.1)
check('a fresh payload is pushed past a stuck copy, within seconds', sent and sent[0][1] == b'PAYLOAD' and sent[0][0] - t0 < 25, round(sent[0][0] - t0, 1) if sent else 'never')
a.kill(); print(f'{ok} passed, {bad} failed'); sys.exit(bad > 0)
