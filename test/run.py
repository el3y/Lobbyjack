#!/usr/bin/env python3
"""End-to-end test: real relay, real console link and menu, pretend games.
SPDX-License-Identifier: GPL-3.0-or-later"""
import http.client, json, os, random, re, shutil, socket, subprocess, sys, tempfile, threading, time
from urllib.parse import urlencode
here = os.path.dirname(os.path.abspath(__file__)); tmp = tempfile.mkdtemp(); ok = bad = 0
import atexit, shutil; atexit.register(shutil.rmtree, tmp, True)  # each run used to leave its folder (300 MB of screenshots for the app test) in /tmp
def check(name, cond, info=''):
    global ok, bad
    ok, bad = ok + bool(cond), bad + (not cond)
    print(('PASS ' if cond else 'FAIL ') + name + (f'   [{info}]' if info != '' else ''), flush=True)
def until(f, t=10):
    end = time.time() + t
    while time.time() < end:
        r = f()
        if r: return r
        time.sleep(.1)
    return f()
class Proc:
    def __init__(s, *a):
        s.lines = []; s.p = subprocess.Popen(a, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        threading.Thread(target=lambda: [s.lines.append(l.decode('latin1').strip()) for l in s.p.stdout], daemon=True).start()
    def say(s, t): s.p.stdin.write((t + '\n').encode()); s.p.stdin.flush()
    def has(s, t, w=8): return until(lambda: next((l for l in s.lines if t in l), None), w)
def relay(port=34510): 
    r = Proc(here + '/../relay/lanparty-relay', '-a', '127.0.0.1', '-p', str(port), '-k', tmp + '/relay.key')
    r.code = r.has('connection code').split('code: ')[1]; return r
class Console(Proc):
    n = 0
    def __init__(s, host=0):
        Console.n += 1; s.port = 19040 + Console.n; s.dir = f'{tmp}/c{Console.n}'; s.host = host
        super().__init__(here + '/simcon', s.dir, str(s.port), str(host)); time.sleep(.2)
    def api(s, path, method='POST', head=None, **d):
        c = http.client.HTTPConnection('127.0.0.1', s.port, timeout=5)
        h = {'X-LAN-Party': '1', 'Content-Type': 'application/x-www-form-urlencoded'} if head is None else head
        c.request(method, path if path.startswith('/') else '/api/' + path, urlencode(d) if method == 'POST' else None, h)
        r = c.getresponse(); b = r.read(); s.status = r.status
        try: return json.loads(b)
        except ValueError: return b.decode()
    def state(s): return s.api('state', 'GET')
    def room(s): return s.state()['room']
    def players(s): r = s.room(); return len(r['players']) if r else 0
def port_of(code, p): a = code.split(':'); a[2] = str(p); return ':'.join(a)

R = relay(); A, B, C = Console(1), Console(), Console()
check('menu page loads', '<title>Lobbyjack</title>' in A.api('/', 'GET'))
check('not set up before a code is given', A.state()['relay'] == 0)
check('bad connection code refused', 'error' in A.api('relay', code='lanparty:127.0.0.1:34510:1234'))
for c, n in ((A, 'Alice'), (B, 'Bob'), (C, 'Cat')): c.api('nick', name=n); c.api('relay', code=R.code)
check('three consoles sign in', all(until(lambda c=c: c.state()['online']) for c in (A, B, C)))

print('\n-- rooms'); A.api('create', name='Ghosts Night', max=4, public=1)
check('create a room', until(lambda: A.players() == 1)); B.api('list')
check('room appears in the public list', until(lambda: [r['name'] for r in B.state()['rooms']] == ['Ghosts Night']), B.state()['rooms'])
B.api('join', name='ghosts night'); check('second player joins', until(lambda: A.players() == 2 and B.players() == 2))
check('players see nicknames and game', {p['nick'] for p in B.room()['players']} == {'Alice', 'Bob'} and B.room()['players'][0]['game'] == 'Call of Duty: Ghosts'.replace('"', ''))
C.api('create', name='Ghosts Night'); check('duplicate room name refused', until(lambda: 'taken' in C.state()['trouble']))
C.api('create', name='Secret', **{'pass': 'hunter2'}); until(lambda: C.players() == 1); B2 = Console(); B2.api('relay', code=R.code); until(lambda: B2.state()['online'])
B2.api('list'); time.sleep(.6); check('private room is not listed', 'Secret' not in [r['name'] for r in B2.state()['rooms']])

import http.client as hc
h = hc.HTTPConnection('127.0.0.1', A.port); h.request('POST', '/api/picture', b'\x5a' * 28800, {'X-LAN-Party': '1'}); h.getresponse().read(); A.api('look', icon=40); one = lambda: next((p for p in B.room()['players'] if p['nick'] == 'Alice'), {})
check('on a relay others see the icon', until(lambda: one().get('icon') == 40, 25), one()); time.sleep(3); check('but never that there is a picture', one().get('pic') == '', one())
print('\n-- LAN game'); B.say('search'); check("Bob's LAN search finds Alice's match", B.has('FOUND 10.13.'), B.has('FOUND'))
B.say('play 500'); r = B.has('PLAYED', 12); check('500 game messages there and back', r == 'PLAYED 500 of 500', r)
C.say('count'); time.sleep(.2); check('another room hears none of it', C.has('COUNT 0'))
leak = json.dumps([A.state(), B.state()]); check('no real address in anything players see', '127.0.0.1' not in leak and 'mac' not in leak)

print('\n-- passwords and kicks')
B2.api('join', name='Secret', **{'pass': 'wrong'}); check('wrong password refused', until(lambda: 'Wrong password' in B2.state()['trouble']))
B2.api('join', name='Secret', **{'pass': 'hunter2'}); check('right password works', until(lambda: B2.players() == 2))
me = next(p['id'] for p in C.room()['players'] if p['you']); B2.api('kick', id=me); time.sleep(.6); check('a guest cannot kick the host', C.players() == 2)
you = next(p['id'] for p in C.room()['players'] if not p['you']); C.api('kick', id=you, ban=1); check('host can ban', until(lambda: C.players() == 1 and 'banned' in B2.state()['trouble']))
B2.api('join', name='Secret', **{'pass': 'hunter2'}); time.sleep(1.5); check('banned player cannot return', B2.players() == 0 and 'banned' in B2.state()['trouble'])
C.api('leave'); until(lambda: not C.room()); 
G = Console(); G.api('relay', code=R.code); until(lambda: G.state()['online']); A2 = Console(); A2.api('relay', code=R.code); until(lambda: A2.state()['online']); A2.api('create', name='Vault', **{'pass': 'abc'}); until(lambda: A2.players())
for i in range(9): G.api('join', name='Vault', **{'pass': str(i)}); until(lambda: G.state()['trouble'], 3); time.sleep(.2)
check('password guessing is cut off', until(lambda: 'Too many' in G.state()['trouble'], 4), G.state()['trouble'])

print('\n-- cheating'); B2.api('leave'); C.api('join', name='Ghosts Night'); until(lambda: A.players() == 3)
for c in ('spoofmac', 'spoofip', 'badlen', 'tcp'): C.say(c)
time.sleep(.8); check('faked senders, lengths and protocols are dropped', not [l for l in A.lines + B.lines if l.startswith('ODD')])
C.say('advert'); check('a claimed LAN address is wiped', A.has('ADVERT 00000000'))
A.say('count'); time.sleep(.3); C.say('flood'); time.sleep(2); A.say('count'); time.sleep(.3); n = int([l for l in A.lines if l.startswith('COUNT')][-1].split()[1])
check('broadcast flood is limited', 0 < n < 800, f'{n} of 3000 got through'); G.api('create', name='Junkyard'); until(lambda: G.players()); G.say('junk'); G.has('JUNKED'); time.sleep(.5); check('relay survives junk from a signed-in player', R.p.poll() is None and A.players() == 3)
u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); u.settimeout(.2); biggest = 0
for i in range(20000):
    k = random.choice([1, 2, 17, 30, 64, 147, 200, 1400]); p = bytearray(os.urandom(k)); p[0] = random.randrange(7)
    if k > 1: p[1] = 1
    u.sendto(p, ('127.0.0.1', 34510))
    if i % 500 == 0: time.sleep(.002)
try:
    while 1: biggest = max(biggest, len(u.recv(3000)))
except OSError: pass
check('relay survives 20,000 random messages', R.p.poll() is None and B.players() == 3); check('strangers get replies smaller than requests', biggest <= 17, f'{biggest} bytes')

print('\n-- bad networks')
class Bad(threading.Thread):  # sits between a console and the relay
    def __init__(s, port, loss=0, delay=0, dup=0, tap=None):
        super().__init__(daemon=True); s.f = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.f.bind(('127.0.0.1', port)); s.b = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.b.connect(('127.0.0.1', 34510)); s.c = None; s.o = (loss, delay, dup); s.seen = []; s.tap = tap; s.start(); threading.Thread(target=s.back, daemon=True).start()
    def go(s, f, d):
        loss, delay, dup = s.o; s.seen.append(d)
        if s.tap: d = s.tap(d)
        for _ in range(1 + (random.random() < dup)):
            if random.random() >= loss: threading.Timer(delay * (.7 + .6 * random.random()), f, [d]).start()
    def run(s):
        while 1: d, s.c = s.f.recvfrom(4000); s.go(s.b.send, d)
    def back(s):
        while 1:
            try: s.go(lambda d: s.f.sendto(d, s.c), s.b.recv(4000))
            except OSError: time.sleep(.05)
x = Bad(35001, loss=.15, delay=.04, dup=.2); D = Console(); D.api('relay', code=port_of(R.code, 35001)); check('signs in with 15% loss, jitter and duplicates', until(lambda: D.state()['online'], 25)); D.api('join', name='Ghosts Night'); check('joins a room on that connection', until(lambda: D.players() == 4, 15))
E1 = Console(); E1.api('join', name='x y'); B2.p.kill(); G.p.kill()
E1.api('relay', code=R.code); until(lambda: E1.state()['online']); E1.api('join', name='Ghosts Night'); check('full room refuses a fifth player', until(lambda: 'full' in E1.state()['trouble']))
y = Bad(35002, delay=.5); F = Console(); F.api('relay', code=port_of(R.code, 35002)); check('signs in with a full second of lag', until(lambda: F.state()['online'], 25)); F.p.kill()
plain = b''.join(x.seen); check('names, rooms and game data are unreadable on the wire', not any(w in plain for w in (b'Ghosts', b'getinfo', b'Player', b'Night')))
before = A.state(); [x.b.send(d) for d in x.seen[-300:]]; time.sleep(.5); check('replayed messages change nothing', A.players() == 4 and R.p.poll() is None)
z = Bad(35003, tap=lambda d: d[:-1] + bytes([d[-1] ^ 1])); H = Console(); H.api('relay', code=port_of(R.code, 35003)); time.sleep(3); check('altered messages are rejected', not H.state()['online']); H.p.kill()
w = R.code[:-1] + ('0' if R.code[-1] != '0' else '1'); I = Console(); I.api('relay', code=w); check('a relay with the wrong key is refused', until(lambda: 'connection code' in I.state()['trouble'], 16) and not I.state()['online'], I.state()['trouble']); I.p.kill()

print('\n-- menu safety'); n = A.state()['nick']
A.api('nick', head={'Content-Type': 'application/x-www-form-urlencoded'}, name='Hacked'); check('another web site cannot change settings', A.status == 404 and A.state()['nick'] == n)
A.api('state', 'GET', head={'Host': 'evil.example'}); check('a disguised web address is refused', A.status == 403)
A.api('nick', name='<img src=x>"\\'); check('names cannot carry code', A.state()['nick'] == 'img srcx' , A.state()['nick']); A.api('nick', name='Alice')

print('\n-- restarts'); D.p.kill(); C.p.kill(); R.p.terminate(); R.p.wait(); time.sleep(1); R2 = relay(); check('same connection code after a restart', R2.code == R.code)
check('consoles return to their room by themselves', until(lambda: A.players() >= 2 and B.players() >= 2, 40)); B.lines.clear(); B.say('search'); check('and LAN search works again', B.has('FOUND 10.13.'))
check('Alice is still host', next(p['nick'] for p in A.room()['players'] if p['host']) == 'Alice'); logs = '\n'.join(R.lines[2:] + R2.lines[2:]); check('relay log holds no addresses or names', not re.search(r'127\.0\.0\.1|Alice|Bob|Ghosts', logs)); check('nothing about players on disk', sorted(os.listdir(tmp))[-1] == 'relay.key')
for p in (A, B, A2, E1, R2): p.p.kill()
shutil.rmtree(tmp); print(f'\n{ok} passed, {bad} failed'); sys.exit(bad > 0)
