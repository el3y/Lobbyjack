#!/usr/bin/env python3
"""The program's screens, driven by button presses, with the real menu code behind them.
Pictures are kept when a folder is given. SPDX-License-Identifier: GPL-3.0-or-later"""
import http.client, http.server, json, os, socket, subprocess, sys, tempfile, threading, time
from urllib.parse import parse_qs
here = os.path.dirname(os.path.abspath(__file__)); tmp = tempfile.mkdtemp(); out = sys.argv[1] if len(sys.argv) > 1 else tmp; os.makedirs(out, exist_ok=True); ok = bad = 0
import atexit, shutil; atexit.register(shutil.rmtree, tmp, True)  # each run used to leave its folder (300 MB of screenshots for the app test) in /tmp
def check(n, c, i=''):
    global ok, bad; ok += bool(c); bad += not c; print(('PASS ' if c else 'FAIL ') + n + (f'   [{i}]' if i != '' else ''), flush=True)
def until(f, t=12):
    e = time.time() + t
    while time.time() < e:
        r = f()
        if r: return r
        time.sleep(.05)
    return f()
# PSXNet's local port: lines of JSON, with other players' traffic mixed in
class PX: on = False; offline = False; asked = []; rooms = [dict(id='a1b2c3', owner='f' * 32, game_id='PPSA38500', name='Vice "Beach"', member_count=12, max_members=50), dict(id='d4e5f6', owner='e' * 32, game_id='PPSA38500', member_count=50, max_members=50), dict(id='0099aa', owner='d' * 32, game_id='PPSA38500', name='Keys cruise', member_count=3, max_members=50)]
def px_client(c):
    f = c.makefile('rwb'); w = lambda o: (f.write(json.dumps(o, separators=(',', ':')).encode() + b'\n'), f.flush())
    try:
        if PX.offline: w(dict(type='error', error=dict(code='offline', message='psxnet is reconnecting'))); time.sleep(30); return
        w(dict(type='adapter_ready', protocol=1))
        for l in f:
            PX.asked.append(json.loads(l)); w(dict(type='relay', id='gta6-p-1', room_id='x', data='A' * 30000)); w(dict(type='rooms', id='np-7', rooms=[])); w(dict(type='room_list', id=PX.asked[-1]['id'], rooms=PX.rooms))
    except OSError: pass
def px_serve():
    s = socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); s.bind(('127.0.0.1', 19650)); s.listen(8); PX.on = True
    while 1: threading.Thread(target=px_client, args=(s.accept()[0],), daemon=True).start()
L = socket.socket(); L.bind(('127.0.0.1', 0)); L.listen(4); sent = []
def loader():
    while 1:
        c = L.accept()[0]; d = b''
        while (k := c.recv(65536)): d += k
        sent.append(d)
        if d == b'PSXNET FILE' and not PX.on: threading.Thread(target=px_serve, daemon=True).start()
threading.Thread(target=loader, daemon=True).start()
# mock nexHEN: records the SET_PLUGIN messages the app sends to switch a stuck plugin off
NX = socket.socket(); NX.bind(('127.0.0.1', 0)); NX.listen(4); nxseen = []
def nexhen():
    while 1:
        c = NX.accept()[0]; d = c.recv(4096); nxseen.append(d); c.send(b'\x00\x00\x00\x00'); c.close()
threading.Thread(target=nexhen, daemon=True).start()
# the app's own copy of the note (in reality it shares the payload's, but the sim clears that on its
# own startup; here we want the payload-dead case, where the note persists and the app does the clear)
open(tmp + '/app-note.txt', 'w').write('CUSA02819\n')
# a leftover Quake +connect file the app should delete on boot so the game stops rejoining it
os.makedirs(tmp + '/quake'); open(tmp + '/quake/cmdline.txt', 'w').write('+connect 9.9.9.9:27960\n')
open(tmp + '/psxnet.elf', 'wb').write(b'PSXNET FILE')
[os.makedirs(tmp + '/apps/' + i) for i in ('CUSA06014', 'CUSA07202', 'CUSA00419', 'CUSA77777', 'CUSA77778')]; os.makedirs(tmp + '/usb/GoldHEN/plugins')
open(tmp + '/xemonet.txt', 'w').write('CUSA02819\n')
sim = subprocess.Popen([here + '/simcon', tmp + '/c', '19501', '0'], env={**os.environ, 'PX_PORT': '19650', 'PX_LOADER': str(L.getsockname()[1]), 'PX_FILE': tmp + '/psxnet.elf', 'PX_PID': tmp + '/psxnet.pid', 'PX_GAME': tmp + '/gta-open', 'OL_APPS': tmp + '/apps', 'OL_PLUGIN': tmp + '/usb', 'OL_HOME': tmp + '/hen', 'OL_GAME': tmp + '/ps4-open', 'OL_NOTE': tmp + '/xemonet.txt', 'OL_HIDDEN': tmp + '/hidden.txt', 'FR_TEST': '1', 'FR_PORT': '35677', 'UP_LATEST': '99.1.2'}, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT); lines = []
threading.Thread(target=lambda: [lines.append(l.decode('latin1').strip()) for l in sim.stdout], daemon=True).start()
srv = [dict(addr=f'9.9.9.{i}:27016', name=n, map=m, mode=o, players=p, bots=b, max=18, ping=g, locked=k, fav=int(i == 1), recent=int(i == 2)) for i, (n, m, o, p, b, g, k) in enumerate([('[EU] Snipers Only 24/7', 'Strikezone', 'Team Deathmatch', 14, 0, 24, 0), ('Old School Ghosts', 'Octane', 'Domination', 9, 2, 31, 0), ('UK Night Crew', 'Prison Break', 'Search and Destroy', 6, 0, 18, 1)] + [(f'Community server {i} with a really long name that has to be cut somewhere', 'Whiteout', 'Free-for-all', 1, 9, 40 + i, 0) for i in range(14)] + [('Empty one', 'Freight', 'Cranked', 0, 0, 55, 0)])]
over = {'summary': dict(iw6=dict(players=42, servers=9, known=1), s1=dict(players=7, servers=2, known=1), h1=dict(players=0, servers=0, known=1), q3=dict(players=212, servers=30, known=1), wop=dict(players=5, servers=2, known=0), cs=dict(players=640, servers=80, known=1), hl=dict(players=12, servers=4, known=1), oa=dict(players=31, servers=6, known=1)),
        'servers?game=cs': dict(busy=0, total=2, trouble='', waiting='', servers=[dict(addr='7.7.7.1:27015', name='Dust2 Only 24/7', map='de_dust2', mode='Original engine', players=21, bots=0, max=32, ping=38, locked=0, fav=0, recent=0), dict(addr='7.7.7.2:27015', name='Xash community', map='cs_office', mode='Teams', players=6, bots=0, max=16, ping=51, locked=0, fav=0, recent=0)]),
        'servers?game=iw6': dict(busy=0, total=18, trouble='', waiting='', servers=srv), 'servers?game=q3': dict(busy=0, total=0, trouble="Couldn't reach the server list", waiting='', servers=[]),
        'rooms?which=ra': dict(busy=0, total=2, trouble='', rooms=[dict(name='retro_rob', game='Street Fighter III: 3rd Strike', host='retro_rob', addr='', players=0, max=0, locked=0), dict(name='mvc2 lounge', game='Marvel vs. Capcom 2', host='anna', addr='', players=0, max=0, locked=1)]),
        'rooms?which=nx': dict(busy=0, total=1, trouble='', rooms=[dict(name='Mario Kart 8 chill', game='Mario Kart 8 Deluxe', host='luca', addr='5.5.5.5:24872', players=3, max=8, locked=0)])}
posts = []; up = [False]; ver = [None]
class P(http.server.BaseHTTPRequestHandler):
    def log_message(s, *a): pass
    def go(s, m):
        if not up[0]: s.connection.close(); return
        b = s.rfile.read(int(s.headers.get('Content-Length') or 0)); what = s.path[5:]
        if m == 'POST': posts.append((what, {k: v[0] for k, v in parse_qs(b.decode()).items()}))
        if m == 'GET' and what == 'version' and ver[0] is not None: s.send_response(200); s.send_header('Content-Length', str(len(ver[0]))); s.end_headers(); s.wfile.write(ver[0]); return
        if m == 'GET' and what in over: r = json.dumps(over[what]).encode(); st = 200
        elif m == 'POST' and what == 'joinroom': r = b'{}'; st = 200
        else:
            c = http.client.HTTPConnection('127.0.0.1', 19501, timeout=20); c.request(m, s.path, b if m == 'POST' else None, {'X-LAN-Party': s.headers.get('X-LAN-Party') or ''}); q = c.getresponse(); r = b'{}' if what == 'play' else q.read(); st = q.status
        s.send_response(st); s.send_header('Content-Length', str(len(r))); s.end_headers(); s.wfile.write(r)
    def do_GET(s): s.go('GET')
    def do_POST(s): s.go('POST')
h = http.server.ThreadingHTTPServer(('127.0.0.1', 0), P); threading.Thread(target=h.serve_forever, daemon=True).start()
assets = tmp + '/assets'; os.makedirs(assets); open(assets + '/art.bin', 'wb').write(open(here + '/../app/assets/art.bin', 'rb').read()); open(assets + '/lanparty-ps5.elf', 'wb').write(b'PAYLOAD')
_bg = here + '/../app/assets/background.bin'
if os.path.exists(_bg): open(assets + '/background.bin', 'wb').write(open(_bg, 'rb').read())
open(tmp + '/port.txt', 'w').write(str(h.server_port) + '\n')  # the live menu port; APP_MENU below is dead, so connecting proves the app read this
a = subprocess.Popen([here + '/app'], env={**os.environ, 'APP_ASSETS': assets, 'APP_MENU': '1', 'APP_LOADER': str(L.getsockname()[1]), 'APP_NEXHEN': str(NX.getsockname()[1]), 'APP_NOTE': tmp + '/app-note.txt', 'APP_EVENTS': tmp + '/app-events.log', 'APP_QUAKE_DIR': tmp + '/quake', 'APP_PORT_FILE': tmp + '/port.txt'}, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
B = dict(U=0x10, R=0x20, D=0x40, L=0x80, L2=0x100, R2=0x200, L1=0x400, R1=0x800, T=0x1000, O=0x2000, X=0x4000, S=0x8000, OPT=8)
def press(*k, wait=.12):
    for b in k: a.stdin.write(f'b {B[b]:x}\n'.encode()); a.stdin.flush(); time.sleep(wait)
def shot(n, wait=.5):
    time.sleep(wait); a.stdin.write(f'shot {out}/{n}.ppm\n'.encode()); a.stdin.flush(); a.stdout.readline()
TABS_ORDER = ['codx', 'games', 'psxnet', 'xemonet', 'emus', 'recomp', 'lan', 'list', 'friends', 'settings', 'thanks']
cur = ['codx']  # which tab the app shows; it opens on CoD-x, and resets to it after a restart
def goto(name, wait=.12):
    i, j = TABS_ORDER.index(cur[0]), TABS_ORDER.index(name)
    press(*['R2'] * ((j - i) % len(TABS_ORDER)), wait=wait); cur[0] = name
did = lambda what, **d: until(lambda: [p for w, p in posts if w == what and all(p.get(k) == v for k, v in d.items())], 5)
print('\n-- the program')
# APP_MENU is dead (port 1); every check below needs a live connection, so them passing proves the
# app followed the live menu port from port.txt instead of the default.
check("switches the last game's plugin off over nexHEN on boot", until(lambda: any(b'XeMo.prx' in d and b'CUSA02819' in d for d in nxseen)))
check("removes the leftover Quake connect file on boot", until(lambda: not os.path.exists(tmp + '/quake/cmdline.txt')))
shot('00-starting', 1); check('sends its own payload when none is running', until(lambda: b'PAYLOAD' in sent)); ver[0] = b'0.9.1'; up[0] = True
check('an older same-minor payload (0.9.1) is accepted, not rejected as old', did('servers', game='iw6')); ver[0] = None; shot('01-games', 1.5)
press('D', 'D', 'X'); time.sleep(.3); shot('02-password'); press('X', 'R', 'X', 'OPT'); check('a locked server sends its password', did('play', game='iw6', addr='9.9.9.2:27016') and posts[-1][1].get('pass') == 'qw', posts[-1]); shot('03-start-game')
check('its add-on is switched on first', until(lambda: 'PREPARE Ghosts' in lines)); press('X'); check('says when the game is missing or starts it', did('launch', game='iw6')); check('then closes itself so the game can open', until(lambda: a.poll() is not None or b'EXIT' in (a.stdout.readline() or b'')))
HP = str(h.server_port); a.kill(); a = subprocess.Popen(a.args, env={**os.environ, 'APP_ASSETS': assets, 'APP_MENU': str(h.server_port), 'APP_LOADER': str(L.getsockname()[1])}, stdin=subprocess.PIPE, stdout=subprocess.PIPE); time.sleep(1.2); cur[0] = 'codx'
press(*['D'] * 16, wait=.05); shot('04-scrolled'); press('S'); shot('05-empty-shown'); press('OPT'); check('OPTIONS makes a server a favourite', did('favourite', game='iw6', on='1') and posts[-1][1].get('addr', '').startswith('9.9.9.'), posts[-1]); 
press('S'); shot('49-with-room', .3); press('U', 'U', 'U', 'U', 'U', 'U', 'U', 'U', 'U', 'U', 'U', 'U', 'U', 'U', 'U', 'U', wait=.05); press('D', 'OPT'); check('and takes a favourite off again', did('favourite', game='iw6', addr='9.9.9.1:27016', on='0'), posts[-1]); press('S', 'S'); press('R1'); shot('06-aw', 1); check('Advanced Warfare loads its own servers', did('servers', game='s1')); press('R1'); time.sleep(1); shot('47-mwr', 1); check('MW Remastered is a CoD-x game with its own servers', did('servers', game='h1'))
goto('games'); shot('44-lso', 1); press('R1'); shot('06-quake', 1); press('R1'); shot('51-openarena', 1); check('Open Arena has its own server tab', did('servers', game='oa')); press('R1', 'R1', 'R1'); check('so do Team Arena, Classic and Elite Force', did('servers', game='ta') and did('servers', game='q3c') and did('servers', game='ef')); press('R1'); shot('50-padman', 1); check('World of Padman has its own server tab', did('servers', game='wop')); press('R1'); shot('52-halflife', 1); check('Half-Life has its own server tab', did('servers', game='hl')); press('R1'); shot('53-counterstrike', 1); check('and Counter-Strike', did('servers', game='cs')); press('R1'); shot('47-fortnite', 1); press('R1'); shot('48-minecraft', 1); on = lambda: json.loads((lambda c: (c.request('GET', '/api/online'), c.getresponse().read())[1])(http.client.HTTPConnection('127.0.0.1', 19501))); go = lambda i: json.loads((lambda c: (c.request('POST', '/api/launch', f'game=o{i}', {'X-LAN-Party': '1'}), c.getresponse().read())[1])(http.client.HTTPConnection('127.0.0.1', 19501)))
j = on(); G = {(g['name'], g['service']): g for g in j['games']}; h = [k for k, g in G.items() if g['here']]; check('installed games are found by id, and other regions by name', set(h) == {('Project CARS 2', 'XeMoNet'), ('Ace Combat 7', 'XeMoNet'), ('Tekken 7', 'XeMoNet'), ('GTA V', 'XeMoNet'), ('GTA V', 'Los Santos Online')}, h)
check('with no hide list, no game is hidden', not any(g['hidden'] for g in j['games']))
open(tmp + '/hidden.txt', 'w').write('# games I took out\nCUSA07202\nTekken 7\n'); j2 = on(); H = {(g['name'], g['service']): g for g in j2['games']}
check('a hide list marks those games hidden, live, with no restart', H['Ace Combat 7', 'XeMoNet']['hidden'] and H['Tekken 7', 'XeMoNet']['hidden'] and not H['GTA V', 'XeMoNet']['hidden'])
check('removing a game from the hide list brings it straight back', (open(tmp + '/hidden.txt', 'w').write('CUSA07202\n'), not on()['games'][H['Tekken 7', 'XeMoNet']['i']]['hidden'])[1]); os.remove(tmp + '/hidden.txt')
check('versions are compared', G['Tekken 7', 'XeMoNet']['fits'] and G['GTA V', 'Los Santos Online']['fits'] and not G['Ace Combat 7', 'XeMoNet']['fits']); T7 = G['Tekken 7', 'XeMoNet']['i']
check('a missing plugin is explained', 'XeMo.prx' in go(T7).get('error', '') and not [l for l in lines if l.startswith('RULE') and l.endswith('1')]); check('what an earlier run left on is switched off', until(lambda: 'RULE XeMo.prx CUSA02819 0' in lines) and not os.path.exists(tmp + '/xemonet.txt')); open(tmp + '/usb/GoldHEN/plugins/XEMO.prx', 'w').write('x'); open(tmp + '/usb/GoldHEN/plugins/LSOPlugin.prx', 'w').write('L')
check('a different version can still be tried', go(G['Ace Combat 7', 'XeMoNet']['i']) == {}); check('the plugin is copied to nexHEN', open(tmp + '/hen/XeMo.prx').read() == 'x'); check('another region is marked', G['Project CARS 2', 'XeMoNet']['other'] == 1 and G['Tekken 7', 'XeMoNet']['other'] == 0); check('a game that is not here is refused', 'error' in go(G['Rec Room', 'XeMoNet']['i']) and 'error' in go(999))
check('the plugin goes on for XeMoNet', go(T7) == {} and until(lambda: 'RULE XeMo.prx CUSA06014 1' in lines and 'TITLE CUSA06014' in lines)); open(tmp + '/ps4-open', 'w').write('CUSA06014'); check('the game is seen with XeMoNet on', until(lambda: on()['state'] == 2 and on()['last'] == 'Tekken 7') and open(tmp + '/xemonet.txt').read() == 'CUSA06014\n' and 'RULE XeMo.prx CUSA06014 0' not in lines, on()['state']); time.sleep(1); check('and it stays on while the game is open', 'RULE XeMo.prx CUSA06014 0' not in lines); os.remove(tmp + '/ps4-open'); check('leaving the game switches it off', until(lambda: 'RULE XeMo.prx CUSA06014 0' in lines and on()['state'] == 4) and not os.path.exists(tmp + '/xemonet.txt')); check('Los Santos Online loads its plugin for GTA V and takes XeMoNet out', go(G['GTA V', 'Los Santos Online']['i']) == {} and until(lambda: 'RULE LSOPlugin.prx CUSA00419 1' in lines and 'RULE XeMo.prx CUSA00419 0' in lines) and open(tmp + '/hen/LSOPlugin.prx').read() == 'L'); time.sleep(4.5); shot('34-online-ready', 1); press('D', 'D', 'D'); shot('35-online-game'); press('D', 'D'); shot('42-not-installed'); press('R1'); shot('36-setup'); press('D'); shot('37-xemonet'); press('D'); shot('41-ezfn'); press('D'); shot('38-psxnet-setup'); press('D'); shot('40-lso'); press('D','D'); shot('39-rpcn')
goto('emus'); shot('07-retroarch', 1); press('R1'); time.sleep(.8); press('X'); check('Switch rooms can be joined', did('joinroom', addr='5.5.5.5:24872')); shot('08-switch'); press('O', 'R1', 'R1'); shot('09-ps3'); press('R1'); shot('10-dreamcast')
goto('xemonet'); shot('43-xemonet-tab', 4.5); press('D', 'D', 'D', 'D'); shot('44-xemonet-game'); press('X'); check('one press plays it', did('launch', game=f'o{T7}')); time.sleep(1)
a.kill(); a = subprocess.Popen(a.args, env={**os.environ, 'APP_ASSETS': assets, 'APP_MENU': HP, 'APP_LOADER': str(L.getsockname()[1])}, stdin=subprocess.PIPE, stdout=subprocess.PIPE); time.sleep(1.2); cur[0] = 'codx'
goto('friends'); shot('11-friends'); press('X'); shot('12-caution'); press('X'); time.sleep(.3); check('hosting needs a yes: Back is picked first', not [1 for w, p in posts if w == 'host']); press('X', 'L', 'X'); check('then it hosts', did('host', agreed='1', max='4')); shot('13-hosting', 6)
press(*['D'] * 6); press('X'); check('and stops', did('endfriends')); time.sleep(.5); press(*['U'] * 8); press('D', 'X', 'L', 'X'); shot('14-keys'); press('X', 'T', 'X', 'OPT'); check('a friend code goes out as typed', did('friend', agreed='1', code='friend-qQ'), posts[-1])
over['friends'] = dict(mode=3, code='', note='', address=0); pl = lambda i, n, g, **k: dict(id=i, nick=n, game=g, ping=20, host=0, you=0, icon=0, pic='', **{}) | k
over['state'] = dict(relay=0, online=1, nick='El3y', theme=0, icon=0, pic='', game='', ping=20, trouble='', joining=0, total=0, rooms=[], says=[dict(n=1, kind=0, you=0, nick='Kim', text='Ready?'), dict(n=2, kind=0, you=1, nick='El3y', text='One sec'), dict(n=3, kind=1, you=0, nick='Sam', text='iw6 9.9.9.2:27016 UK Night Crew')], room=dict(name='Friends', locked=0, public=0, max=4, players=[pl(1, 'Sam', 'Call of Duty: Ghosts v1.20', host=1), pl(2, 'El3y', 'Call of Duty: Ghosts v1.21', you=1), pl(3, 'Kim', 'Call of Duty: Ghosts v1.21')]))
shot('32-versions', 3); press(*['U'] * 9); press(*['D'] * 3); shot('45-message'); press('X'); time.sleep(.3); press('X', 'T', 'X', 'OPT'); check('a message goes out as typed', did('say', text='qQ'), posts[-1]); time.sleep(.3); press('D'); shot('46-invited'); press('X'); check('one press joins a friend\'s server', did('play', game='iw6', addr='9.9.9.2:27016'), posts[-1]); time.sleep(.5); press('O'); time.sleep(.3); over.pop('state'); over.pop('friends'); time.sleep(2); press('O'); time.sleep(.3); press('O'); time.sleep(.2); goto('lan'); shot('15-lan', 1); goto('list'); shot('29-list', 1); press('D', 'D', 'D', 'D', 'D', 'D', 'D', 'X'); shot('30-list-open'); press('D', 'D'); shot('31-list-game')
L2 = json.loads((lambda c: (c.request('GET', '/api/lan'), c.getresponse().read())[1])(http.client.HTTPConnection('127.0.0.1', 19501)))['games']; mine = {g['name']: g['have'] for g in L2 if g['have']}
check('installed games are matched to the right entry', mine == {'Ghosts': '1.21', 'Modern Warfare Remastered': '1.15', 'Black Ops III': '1.33', 'F1 22': '?'}, mine); check('every game has what the list needs', all(g['name'] and g['group'] and g['system'] for g in L2) and len({g['name'] for g in L2}) == len(L2), len(L2)); goto('psxnet'); shot('16-psxnet-off', 1.5); check('PSXNet is not touched until asked', b'PSXNET FILE' not in sent); press('X', 'X'); check('PSXNet starts from its own file', until(lambda: b'PSXNET FILE' in sent)); check('its rooms are asked for, and nothing else', until(lambda: PX.asked, 15) and all(q == {'type': 'room_list', 'id': 'lanparty-1'} for q in PX.asked), PX.asked[:2])
g = lambda: json.loads((lambda c: (c.request('GET', '/api/psxnet'), c.getresponse().read())[1])(http.client.HTTPConnection('127.0.0.1', 19501, timeout=5))); r = until(lambda: len(g()['rooms']) == 3 and g()); dummy = subprocess.Popen([sys.executable, '-c', f'import fcntl,os,time; f=open({tmp + "/psxnet.pid"!r},"w"); fcntl.flock(f,fcntl.LOCK_EX); f.write(str(os.getpid())); f.flush(); time.sleep(90)']); time.sleep(.5)
open(tmp + '/gta-open', 'w').close(); time.sleep(2.6); check('PSXNet is left alone while GTA VI is open', dummy.poll() is None); os.remove(tmp + '/gta-open'); time.sleep(.8); check('and for a while after', dummy.poll() is None); check('then it is closed', until(lambda: dummy.poll() == -15, 6), dummy.poll())
c = http.client.HTTPConnection('127.0.0.1', 19501); c.request('POST', '/api/psxnet', 'game=stop', {'X-LAN-Party': '1'}); check('a stale number is never closed', b"isn't running" in c.getresponse().read())
check('rooms come through, names cleaned', r and r['rooms'][0] == {'id': 'a1b2c3', 'game': 'GTA VI', 'name': 'Vice Beach', 'players': 12, 'max': 50}, r); shot('17-psxnet', 2); press('D', 'D'); shot('18-psxnet-room')
goto('recomp'); shot('19-recomp'); goto('settings'); shot('20-settings'); time.sleep(.3)
lt = (lambda c: (c.request('GET', '/api/logtail', headers={'X-LAN-Party': '1'}), c.getresponse().read())[1])(http.client.HTTPConnection('127.0.0.1', 19501)); check('the log tail endpoint serves recent lines', b'Modern Warfare Remastered: 7 listed' in lt, lt[:60])
lv = (lambda c: (c.request('GET', '/api/latest'), c.getresponse().read())[1])(http.client.HTTPConnection('127.0.0.1', 19501)); check('the newest release the payload saw is there for the Settings screen', lv == b'99.1.2', lv)
lg = (lambda c: (c.request('GET', '/log'), c.getresponse().read())[1])(http.client.HTTPConnection('127.0.0.1', 19501)); check('the full log opens in a browser at /log with no header needed', b'=====' in lg, lg[:40])
press('D', 'X'); shot('23-icon'); press('R', 'R', 'R', 'R', 'R', 'X', 'R', 'R', 'R', 'R', 'R', 'X'); shot('24-icon-picked'); press('X'); check('an icon can be chosen', did('look', icon=str(1 + 5 + 32 * 5)), posts[-1])
hh = http.client.HTTPConnection('127.0.0.1', 19501); import math
hh.request('POST', '/api/picture', b''.join((((x * 31 // 119) << 11) | ((y * 63 // 119) << 5) | (31 if math.hypot(x - 60, y - 60) < 30 else 4)).to_bytes(2, 'little') for y in range(120) for x in range(120)), {'X-LAN-Party': '1'}); hh.getresponse().read(); shot('25-picture', 3)
press('D', 'X', 'R'); shot('26-theme'); press('R'); shot('27-green'); press('O'); time.sleep(.3); check('Back leaves the theme alone', not [1 for w, p in posts if w == 'look' and 'theme' in p]); press('X', 'R', 'R', 'R', 'X'); check('a theme can be chosen', did('look', theme='3'), posts[-1]); shot('28-purple', 3); press('U', 'U', 'X'); press(*['S'] * 17, wait=.04); press('X', 'OPT'); check('the name can be changed', did('nick', name='q'), posts[-1]); goto('thanks'); shot('21-thanks'); press('R2', 'L2', 'O'); shot('22-close'); press('O'); check('Back keeps it open', a.poll() is None); press('O', 'L', 'X'); check('Close closes it', a.stdout.readline() == b'EXIT\n' and until(lambda: a.poll() == 0), a.poll())
PX.offline = True; http.client.HTTPConnection('127.0.0.1', 19501).request('POST', '/api/psxnet', 'game=', {'X-LAN-Party': '1'}); check('PSXNet without its server shows as offline', until(lambda: g()['status'] == 1 and not g()['rooms'], 12), g())
check('nothing crashed', sim.poll() is None and not [l for l in lines if 'ERROR' in l or 'runtime error' in l]); sim.kill(); print(f'{ok} passed, {bad} failed'); sys.exit(bad > 0)
