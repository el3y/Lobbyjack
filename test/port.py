#!/usr/bin/env python3
"""A copy wedged by a game launch can hold the menu port and ignore even SIGKILL, so fighting it to
the death leaves the menu dead until the console is restarted. Instead the fresh payload must move to
a spare port and record it, so the app follows. SPDX-License-Identifier: GPL-3.0-or-later"""
import os, socket, subprocess, sys, tempfile, time, urllib.request
here = os.path.dirname(os.path.abspath(__file__)); tmp = tempfile.mkdtemp(); ok = bad = 0
import atexit, shutil; atexit.register(shutil.rmtree, tmp, True)  # each run used to leave its folder (300 MB of screenshots for the app test) in /tmp
def check(n, c, i=''):
    global ok, bad; ok += bool(c); bad += not c; print(('PASS ' if c else 'FAIL ') + n + (f'   [{i}]' if i != '' else ''), flush=True)

# a stuck copy holds the base port and never lets go
held = socket.socket(); held.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
held.bind(('127.0.0.1', 0)); base = held.getsockname()[1]; held.listen(1)

portfile = tmp + '/port.txt'
p = subprocess.Popen([here + '/simcon', tmp, str(base), '0'],
                     env={**os.environ, 'LP_PORT_FILE': portfile},
                     stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)

# it should give up on the held base, move to a spare port, and write it
got = 0; e = time.time() + 20
while time.time() < e:
    if os.path.exists(portfile):
        try: got = int(open(portfile).read().strip())
        except ValueError: got = 0
        if got and got != base: break
    time.sleep(.2)

check('the menu moves off the held port to a spare one', got and got != base and got > base, got)
check('the spare port is within the probe range and even', got and base < got <= base + 12 and (got - base) % 2 == 0, got)

answered = False
if got and got != base:
    try: answered = b'' == b'' and len(urllib.request.urlopen(f'http://127.0.0.1:{got}/api/version', timeout=3).read()) >= 0
    except Exception: answered = False
check('the menu answers on the spare port', answered, got)

p.kill(); held.close(); print(f'{ok} passed, {bad} failed'); sys.exit(bad > 0)
