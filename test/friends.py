#!/usr/bin/env python3
"""Friends only: hosting on a console, with a pretend home router.
SPDX-License-Identifier: GPL-3.0-or-later"""
import http.client, http.server, json, os, re, shutil, socket, subprocess, sys, tempfile, threading, time
from urllib.parse import urlencode
here = os.path.dirname(os.path.abspath(__file__)); tmp = tempfile.mkdtemp(); ok = bad = 0
import atexit, shutil; atexit.register(shutil.rmtree, tmp, True)  # each run used to leave its folder (300 MB of screenshots for the app test) in /tmp
def check(n, c, i=''):
    global ok, bad; ok += bool(c); bad += not c; print(('PASS ' if c else 'FAIL ') + n + (f'   [{i}]' if i != '' else ''), flush=True)
def until(f, t=15):
    e = time.time() + t
    while time.time() < e:
        r = f()
        if r: return r
        time.sleep(.1)
    return f()
class R: ip = '127.0.0.1'; ports = {}; only_forever = False; loc = None; on = True; calls = []
class Web(http.server.BaseHTTPRequestHandler):
    def log_message(s, *a): pass
    def out(s, b, c=200): b = b.encode(); s.send_response(c); s.send_header('Content-Length', str(len(b))); s.end_headers(); s.wfile.write(b)
    def do_GET(s): s.out('<root><service><serviceType>urn:schemas-upnp-org:service:Layer3Forwarding:1</serviceType><controlURL>/no</controlURL></service><service><serviceType>urn:schemas-upnp-org:service:WANIPConnection:1</serviceType><controlURL>/ctl/IP</controlURL></service></root>')
    def do_POST(s):
        b = s.rfile.read(int(s.headers['Content-Length'])).decode(); act = s.headers['SOAPAction'].strip('"').split('#')[1]; g = lambda t: re.search(f'<{t}>(.*?)</{t}>', b).group(1); R.calls.append(act)
        if s.path != '/ctl/IP': return s.out('', 404)
        if act == 'GetExternalIPAddress': return s.out(f'<s:Envelope><NewExternalIPAddress>{R.ip}</NewExternalIPAddress></s:Envelope>')
        if act == 'AddPortMapping':
            if R.only_forever and g('NewLeaseDuration') != '0': return s.out('<errorCode>725</errorCode></s:Envelope>', 500)
            R.ports[g('NewExternalPort')] = (g('NewInternalClient'), g('NewProtocol'), g('NewLeaseDuration'))
        else: R.ports.pop(g('NewExternalPort'), None)
        s.out('<s:Envelope></s:Envelope>')
w = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Web); threading.Thread(target=w.serve_forever, daemon=True).start(); WP = w.server_port
u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); u.bind(('127.0.0.1', 0)); UP = u.getsockname()[1]
def ssdp():
    while 1:
        d, a = u.recvfrom(2000)
        if R.on and b'M-SEARCH' in d: u.sendto(f'HTTP/1.1 200 OK\r\nLOCATION: {R.loc or f"http://127.0.0.1:{WP}/d.xml"}\r\n\r\n'.encode(), a)
threading.Thread(target=ssdp, daemon=True).start()
class Con:
    n = 0
    def __init__(s, fp=35510):
        Con.n += 1; s.port = 19140 + Con.n; s.dir = f'{tmp}/{Con.n}'; s.lines = []
        s.p = subprocess.Popen([here + '/simcon', s.dir, str(s.port), '1' if Con.n == 1 else '0'], env={**os.environ, 'FR_TEST': str(UP), 'FR_PORT': str(fp)}, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        threading.Thread(target=lambda: [s.lines.append(l.decode('latin1').strip()) for l in s.p.stdout], daemon=True).start(); time.sleep(.3)
    def say(s, t): s.p.stdin.write((t + '\n').encode()); s.p.stdin.flush()
    def api(s, path, m='POST', **d):
        c = http.client.HTTPConnection('127.0.0.1', s.port, timeout=25); c.request(m, '/api/' + path, urlencode(d) if m == 'POST' else None, {'X-LAN-Party': '1'}); return json.loads(c.getresponse().read())
    def f(s): return s.api('friends', 'GET')
    def names(s): r = s.api('state', 'GET')['room']; return sorted(p['nick'] for p in r['players']) if r else []
    def ini(s): return open(s.dir + '/config.ini').read()
print('\n-- friends only'); A, B, C = Con(), Con(), Con()
relay = 'lanparty:127.0.0.1:34999:' + 'ab' * 32
for c, n in ((A, 'Alice'), (B, 'Bob'), (C, 'Cat')): c.api('nick', name=n)
B.api('relay', code=relay)
check('hosting needs the warning accepted', 'warning' in A.api('host', max=4).get('error', '') and A.f()['mode'] == 0 and not R.calls)
check('so does joining', 'warning' in B.api('friend', code='x').get('error', ''))
check('host starts', A.api('host', max=3, agreed=1) == {}); code = until(lambda: A.f()['code']); check('host gets a code', re.fullmatch(r'friend-[\w-]{51}', code), code)
check('router opens only the one port, for a limited time', R.ports == {'35510': ('127.0.0.1', 'UDP', '14400')}, R.ports)
check('host is in the room', until(lambda: A.names() == ['Alice']))
check('wrong codes are refused', all(B.api('friend', agreed=1, code=x).get('error') for x in ('', 'friend-', code[:-1], code + 'A', 'friend-' + 'A' * 51, relay, 'friend-"><b>')))
B.api('friend', agreed=1, code=' ' + code + ' '); check('friend joins with the code', until(lambda: A.names() == B.names() == ['Alice', 'Bob'], 25), B.names())
B.say('search'); check("friend's LAN search finds the host's game", until(lambda: any('FOUND 10.13.' in l for l in B.lines)), [l for l in B.lines if 'FOUND' in l])
C.api('friend', agreed=1, code=code); check('a third friend joins', until(lambda: len(C.names()) == 3)); check('the others are told who came in, and the newcomer is not told about themselves', until(lambda: any(l.startswith('TOAST \x01') and ' joined ' in l for l in A.lines) and any(l.startswith('TOAST \x01') and ' joined ' in l for l in B.lines)) and not any(' joined ' in l for l in C.lines), [l for l in A.lines + C.lines if 'TOAST' in l]); D = Con(); D.api('friend', agreed=1, code=code); check('a full room refuses the next', until(lambda: 'full' in D.api('state', 'GET')['trouble']), D.api('state', 'GET')['trouble'])
seen = json.dumps(C.api('state', 'GET')) + json.dumps(C.f()); check("friends are never shown each other's address", '127.0.0.1' not in seen)
D.api('create', name='Sneaky'); time.sleep(2); check("guests can't make rooms on the host's console", D.names() == [])
check('the saved relay is not lost', relay in B.ini() and 'friend' not in B.ini().lower(), ''); B.api('nick', name='Bobby'); check('even after another setting is saved', relay in B.ini())
def raw(c, m, path, body=None):
    h = http.client.HTTPConnection('127.0.0.1', c.port, timeout=10); h.request(m, path, body, {'X-LAN-Party': '1'}); r = h.getresponse(); return r.status, r.read()
pic = lambda n: bytes((i * n + i // 251) & 255 for i in range(28800)); see = lambda c, who: next((p for p in (c.api('state', 'GET')['room'] or {'players': []})['players'] if p['nick'] == who), {})
for c, n in ((A, 7), (B, 13)): check('a picture is accepted', raw(c, 'POST', '/api/picture', pic(n)) == (200, b'{}'))
check('anything of another size is not', b'error' in raw(C, 'POST', '/api/picture', b'x' * 100)[1]); C.api('look', icon=1 + 7 + 32 * 5, theme=3)
got = lambda c, who, n: (s := see(c, who).get('pic')) and raw(c, 'GET', '/api/pic?s=' + s) == (200, pic(n))
check('friends see the host\'s picture', until(lambda: got(B, 'Alice', 7) and got(C, 'Alice', 7), 25)); check('the host sees theirs', until(lambda: got(A, 'Bobby', 13), 25)); check('and friends see each other\'s', until(lambda: got(C, 'Bobby', 13), 25))
check('a chosen icon arrives', until(lambda: see(A, 'Cat').get('icon') == 168 and see(B, 'Cat').get('icon') == 168 and see(A, 'Cat')['pic'] == ''), see(A, 'Cat')); check('theme is kept on this console only', C.api('state', 'GET')['theme'] == 3 and A.api('state', 'GET')['theme'] == 0)
A.api('look', picture='none'); check('a removed picture goes for everyone', until(lambda: see(B, 'Alice').get('pic') == '' and see(C, 'Alice').get('pic') == '')); check('silly values are refused', all('error' in A.api('look', **k) for k in (dict(theme=99), dict(icon=-1), dict(icon=99999)))); check('unknown pictures are not found', raw(A, 'GET', '/api/pic?s=' + '0' * 16)[0] == 404 and raw(A, 'GET', '/api/pic?s=../../etc')[0] == 404)
heard = lambda c: [(m['nick'], m['you'], m['kind'], m['text']) for m in c.api('state', 'GET')['says']]
check('a message is sent', B.api('say', text='Hi  "all" \\ <b>ok?</b> \u00a3\x07') == {}); want = "Hi 'all' / <b>ok?</b>"
check('everyone in the room gets it, made safe', until(lambda: all(heard(c) for c in (A, B, C))) and heard(A) == [('Bobby', 0, 0, want)] and heard(B) == [('Bobby', 1, 0, want)] and heard(C) == heard(A), heard(A))
check('it pops up for the others only', until(lambda: any(l.startswith('TOAST \x01Bobby: Hi') for l in A.lines)) and not any(l.startswith('TOAST \x01Bobby:') for l in B.lines))
check('an invitation carries the server', A.api('say', game='iw6', addr='9.9.9.1:27016', text='Snipers 24/7') == {} and until(lambda: heard(C)[-1] == ('Alice', 0, 1, 'iw6 9.9.9.1:27016 Snipers 24/7')), heard(C)[-1]); check('and says where', until(lambda: any('wants you to join them on Snipers 24/7' in l for l in C.lines)))
check('an invented server is not joined', 'error' in C.api('play', game='iw6', addr='9.9.9.1:27016;quit')); check('an empty message is refused', 'error' in B.api('say', text='  '))
for i in range(40): B.api('say', text=f'spam {i}')
time.sleep(1); n = len([1 for x in heard(A) if x[3].startswith('spam')]); check('a flood is held back', 1 <= n <= 8, n); check('a long one is cut', time.sleep(3) or C.api('say', text='x' * 190) == {} and until(lambda: len(heard(A)[-1][3]) == 160), len(heard(A)[-1][3]))
B.api('endfriends'); check('a friend can leave', until(lambda: A.names() == ['Alice', 'Cat']) and B.f()['mode'] == 0)
import stat as _s
check('the key and settings are only for Lobbyjack', all(_s.S_IMODE(os.stat(f'{A.dir}/{f}').st_mode) == 0o600 for f in ('identity.key', 'config.ini')))
def getlog(h): c = http.client.HTTPConnection('127.0.0.1', A.port, timeout=9); c.request('GET', '/api/log', None, h); r = c.getresponse(); return r.status, r.read().decode('latin1')
open(A.dir + '/LANParty.log', 'w').write('first\n' + 'x' * 300000 + '\nlast line\n'); open(A.dir + '/xemonet-crash.txt', 'w').write('syscall 591\n'); st, lg = getlog({'X-LAN-Party': '1'})
check('the phone can fetch the end of the logs', st == 200 and 'last line' in lg and 'syscall 591' in lg and 'first' not in lg and len(lg) < 210000, (st, len(lg))); check('other web pages cannot', getlog({})[0] == 404)
check('messages need a room', 'error' in B.api('say', text='hi') and heard(B) == [])
A.api('endfriends'); check('stopping closes the router port', R.ports == {} and A.f()['mode'] == 0 and A.f()['code'] == ''); check('and the room', until(lambda: C.names() == []))
check('friend is told why', until(lambda: 'still hosting' in C.api('state', 'GET')['trouble'], 20), C.api('state', 'GET')['trouble'])
R.only_forever = True; A.api('host', max=4, agreed=1); new = until(lambda: A.f()['code']); check('a new code every time', new and new != code); check('works with routers that refuse a time limit', R.ports and R.ports['35510'][2] == '0')
D.api('friend', agreed=1, code=code); check('the old code no longer works', until(lambda: 'code' in D.api('state', 'GET')['trouble'], 25) and D.names() == [], D.api('state', 'GET')['trouble']); R.only_forever = False
C.api('endfriends'); D.api('endfriends')  # their dead codes would use up this address's sign-ins
R.ip = '100.70.1.2'; A.api('host', max=4, agreed=1); until(lambda: A.f()['mode'] == 2); s = until(lambda: A.f() if A.f()['note'] else None); check('shared provider address is explained', s and 'shares one address' in s['note'] and not s['code'], s and s['note']); R.ip = '127.0.0.1'
R.loc = f'http://8.8.8.8:{WP}/d.xml'; n = len(R.calls); A.api('host', max=4, agreed=1); s = until(lambda: A.f() if A.f()['note'] and A.f()['mode'] == 2 else None, 20)
check('a reply pointing elsewhere is ignored', s['address'] == 1 and 'AddPortMapping' not in R.calls[n + 1:], s['note']); R.loc = None; R.on = False
check('a typed address is checked', all('error' in A.api('host', max=4, agreed=1, ip=x) for x in ('192.168.0.4', 'abc', '1.2.3', '100.64.0.1')))
A.api('host', max=4, agreed=1, ip='127.0.0.1'); code = until(lambda: A.f()['code'], 20); B.api('friend', agreed=1, code=code); check('a typed address makes a working code', until(lambda: len(B.names()) == 2, 25)); R.on = True
A.api('host', max=4, agreed=1); until(lambda: R.ports); t = time.time(); A.p.stdin.close(); A.p.wait(25); check('closing Lobbyjack closes the port', R.ports == {}, f'{time.time() - t:.1f}s'); check('nothing crashed', A.p.returncode == 0 and all(c.p.poll() is None for c in (B, C, D)) and not any('ERROR' in l or 'runtime error' in l for c in (A, B, C, D) for l in c.lines), [l for c in (A, B, C, D) for l in c.lines if 'rror' in l][:3])
for c in (B, C, D): c.p.kill()
shutil.rmtree(tmp); print(f'\n{ok} passed, {bad} failed'); sys.exit(bad > 0)
