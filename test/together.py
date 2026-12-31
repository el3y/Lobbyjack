#!/usr/bin/env python3
"""Everything that loads plugins, at once, against a stand-in that keeps rules and loads plugins as nexHEN 1.10 does.
SPDX-License-Identifier: GPL-3.0-or-later"""
import json, os, socket, struct, subprocess, sys, tempfile, threading, time
here = os.path.dirname(os.path.abspath(__file__)); ok = bad = 0; t = tempfile.mkdtemp()
import atexit, shutil; atexit.register(shutil.rmtree, t, True)  # each run used to leave its folder (300 MB of screenshots for the app test) in /tmp
def check(n, c, i=''):
    global ok, bad; ok += bool(c); bad += not c; print(('PASS ' if c else 'FAIL ') + n + (f'   [{i}]' if i != '' else ''))
def until(f, s=6):
    e = time.time() + s
    while time.time() < e:
        if f(): return True
        time.sleep(.02)
    return False
for d in ('apps/CUSA06014', 'apps/CUSA07202', 'apps/CUSA00419', 'apps/CUSA00018', 'usb', 'hen'): os.makedirs(f'{t}/{d}')
for f in ('usb/XeMo.prx', 'usb/LSOPlugin.prx', 'hen/CoD-x.sprx', 'hen/DeadOps.sprx', 'hen/Mod.prx'): open(f'{t}/{f}', 'w').write(f)
rules = {('DeadOps.sprx', 'CUSA00005')}; loaded = set(); game = ''; down = False; clashes = []
def start(g):
    global game; game = g; loaded.clear(); loaded.update(p for p, i in rules if i == g); open(t + '/open', 'w').write(g)
def stop():
    global game; os.remove(t + '/open'); game = ''; loaded.clear()
def answer(c):
    d = b''
    def need(n):
        nonlocal d
        while len(d) < n:
            k = c.recv(4096)
            if not k: raise OSError
            d += k
        a, d = d[:n], d[n:]; return a
    cmd = struct.unpack('>I', need(4))[0]
    if cmd == 6:
        assert need(5) == bytes([0, 0, 0, 0, 1]); names = sorted(os.listdir(t + '/hen'))
        x = f'<plugins pid="9" title_id="{game}">' + ''.join(f'<plugin name="{n}" path="/data/nexHEN/plugins/{n}" loaded="{"true" if n in loaded else "false"}" elf="false" auto_all="false" auto_titles="{",".join(i for p, i in sorted(rules) if p == n)}"/>' for n in names) + '<title id="CUSA06014" name="TEKKEN 7"/><title id="CUSA00419" name="GTA"/></plugins>'
        c.sendall(struct.pack('>I', 0) + x.encode()); return
    assert cmd == 5 and need(5) == b'\0\xff\xff\xff\xff'; s = lambda: (need(1), need(struct.unpack('>I', need(4))[0]).decode())[1]
    name = s(); assert need(1) == b'\2'; on = need(1) == b'\1'; title = s()
    if on and not os.path.exists(f'{t}/hen/{name}'): c.sendall(struct.pack('>I', 1) + b'Plugin not found'); return
    (rules.add if on else rules.discard)((name, title))
    if on and game == title: loaded.add(name); clashes.append(name)
    c.sendall(struct.pack('>I', 0) + (b'1' if on else b'0'))
S = socket.socket(); S.bind(('127.0.0.1', 0)); S.listen(8)
def serve():
    while 1:
        c, _ = S.accept()
        try:
            if not down: answer(c)
        except OSError: pass
        c.close()
threading.Thread(target=serve, daemon=True).start(); lines = []
K = socket.socket(); K.bind(('127.0.0.1', 0)); K.listen(8); kc = []
def kserve():
    while 1: kc.append(K.accept()[0]); kc[-1].sendall(b'old: the process pid=1 directly issued a syscall 99 at 0x1\n')
threading.Thread(target=kserve, daemon=True).start()
def run():
    p = subprocess.Popen([here + '/together', t, str(S.getsockname()[1]), str(K.getsockname()[1])], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    threading.Thread(target=lambda: [lines.append(l.rstrip('\n')) for l in p.stdout], daemon=True).start(); return p
p = run()
check('the kernel log is watched from boot', until(lambda: any('[klog]' in l and 'syscall 99' in l for l in lines)))
def say(x, want):
    n = len(lines); p.stdin.write(x + '\n'); p.stdin.flush(); until(lambda: any(l.startswith(want) for l in lines[n:])); return [l for l in lines[n:] if l.startswith(want)][0][len(want) + 1:]
G = {(g['name'], g['service']): f"o{g['i']}" for g in json.loads(say('json', 'JSON'))['games']}; state = lambda: json.loads(say('json', 'JSON'))['state']
T, A, X, L = (G[k] for k in (('Tekken 7', 'XeMoNet'), ('Ace Combat 7', 'XeMoNet'), ('GTA V', 'XeMoNet'), ('GTA V', 'Los Santos Online'))); on = lambda i: ('XeMo.prx', i) in rules
print('\n-- plugins together')
check('CoD-x is set for Ghosts', say('cod CUSA00018', 'COD') == '0'); cod = ('CoD-x.sprx', 'CUSA00018')
check('XeMoNet is set for its game only', say(T, 'PLAY') == 'CUSA06014' and on('CUSA06014') and not on('CUSA00018') and cod in rules)
start('CUSA06014'); check('only XeMoNet gets into that game', until(lambda: state() == 2) and loaded == {'XeMo.prx'}, loaded)
stop(); check('it goes off when the game closes, and CoD-x stays set', until(lambda: not on('CUSA06014')) and cod in rules and ('DeadOps.sprx', 'CUSA00005') in rules)
start('CUSA00018'); time.sleep(.3); check('Ghosts then gets CoD-x and not XeMoNet', loaded == {'CoD-x.sprx'}, loaded); stop()
say(T, 'PLAY'); start('CUSA06014'); time.sleep(.3); os.remove(t + '/open'); time.sleep(.03); open(t + '/open', 'w').write('CUSA06014'); time.sleep(.5); check('one missed look does not switch it off mid-game', on('CUSA06014')); stop(); until(lambda: not on('CUSA06014'))
say(T, 'PLAY'); say(A, 'PLAY'); check('changing your mind leaves only the new game on', until(lambda: not on('CUSA06014')) and on('CUSA07202')); start('CUSA07202'); check('and that one gets XeMoNet', until(lambda: state() == 2)); stop(); until(lambda: not on('CUSA07202'))
say(T, 'PLAY'); time.sleep(.2); say(T, 'PLAY'); start('CUSA06014'); time.sleep(1); check('pressing Play twice still works', on('CUSA06014') and loaded == {'XeMo.prx'}); stop(); check('and goes off once', until(lambda: not on('CUSA06014')))
say(T, 'PLAY'); check('a game that never opens is switched off again', until(lambda: not on('CUSA06014') and state() == 6)); n = len(lines)
rules.add(('Mod.prx', 'CUSA00419')); say(X, 'PLAY'); check('another online plugin for the same game is pointed out', until(lambda: any('Mod.prx loads with this game too' in l for l in lines[n:]))); check('the other network for GTA V takes XeMoNet out', say(L, 'PLAY') == 'CUSA00419' and not on('CUSA00419') and ('LSOPlugin.prx', 'CUSA00419') in rules)
start('CUSA00419'); time.sleep(.3); check('our network loads for GTA V and XeMoNet stays out', 'LSOPlugin.prx' in loaded and 'XeMo.prx' not in loaded, loaded); stop(); check('and it goes off when the game closes', until(lambda: ('LSOPlugin.prx', 'CUSA00419') not in rules)); time.sleep(.5)
n = len(lines); say(T, 'PLAY'); time.sleep(.4); check('games with no rival get no warning', not any('loads with this game too' in l for l in lines[n:])); start('CUSA06014'); until(lambda: state() == 2); down = True; stop(); check('if nexHEN is busy then, it is remembered', until(lambda: any("Couldn't switch XeMoNet off" in l for l in lines)) and on('CUSA06014') and open(t + '/note').read() == 'CUSA06014\n')
p.kill(); down = False; p = run(); check('and done the next time Lobbyjack starts', until(lambda: not on('CUSA06014')) and until(lambda: not os.path.exists(t + '/note')))
say(T, 'PLAY'); start('CUSA06014'); until(lambda: state() == 2); p.kill(); p = run(); time.sleep(.6); check('restarting Lobbyjack mid-game leaves the game alone', on('CUSA06014')); stop(); check('and still switches it off after', until(lambda: not on('CUSA06014')))
n = len(lines); kn = len(kc); say(T, 'PLAY'); until(lambda: len(kc) > kn); time.sleep(.3); start('CUSA06014'); time.sleep(.1); kc[-1].sendall(b'XeMoNet key=SECRET123\nPPRBUG-22859: the process pid=342 directly issued a sys'); time.sleep(.1); kc[-1].sendall(b'call 591 at 0x145525efe\nexception: 0xa002030a (SYSTEM_ILLEGAL_FUNCTION_CALL)\n'); time.sleep(.1); stop()
check('a forbidden system call is named', until(lambda: state() == 7) and json.loads(say('json', 'JSON'))['call'] == 591 and any('system call 591' in l for l in lines[n:]), lines[-2:]); c = open(t + '/crash').read(); check('the log keeps the crash and nothing private', 'syscall 591 at 0x145525efe' in c and '0xa002030a' in c and 'SECRET' not in c and 'syscall 99' not in c, c)
check('nothing was pushed into a running game', not clashes, clashes); check('every other rule is as it was', rules == {cod, ('DeadOps.sprx', 'CUSA00005'), ('Mod.prx', 'CUSA00419')}, rules)
check('no errors', p.poll() is None and not [l for l in lines if 'Sanitizer' in l or 'runtime error' in l]); p.kill()
print(f'\n{ok} passed, {bad} failed'); sys.exit(bad > 0)
