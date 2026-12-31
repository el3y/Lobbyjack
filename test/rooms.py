#!/usr/bin/env python3
"""Emulator rooms, against stand-ins that answer in each project's own format.
SPDX-License-Identifier: GPL-3.0-or-later"""
import http.server, json, os, random, shutil, subprocess, sys, tempfile, threading, time, urllib.request
from urllib.parse import urlencode
here = os.path.dirname(os.path.abspath(__file__)); tmp = tempfile.mkdtemp(); ok = bad = 0
import atexit, shutil; atexit.register(shutil.rmtree, tmp, True)  # each run used to leave its folder (300 MB of screenshots for the app test) in /tmp
def check(n, c, i=''):
    global ok, bad; ok += bool(c); bad += not c; print(('PASS ' if c else 'FAIL ') + n + (f'   [{i}]' if i != '' else ''), flush=True)
f = lambda **k: {'fields': {'id': 1, 'username': 'Ann', 'country': 'gb', 'game_name': 'Mario Kart 64', 'core_name': 'Mupen64Plus-Next', 'ip': '81.2.69.142', 'port': 55435, 'has_password': False, 'connectable': True, 'player_count': 1, 'spectator_count': 0, **k}}
room = lambda **k: {'address': '81.2.69.142', 'description': 'a "quoted" } ] text \\', 'externalGuid': 'x', 'hasPassword': False, 'maxPlayers': 8, 'name': 'MK8 Europe', 'netVersion': 1, 'owner': 'o', 'players': [{'nickname': 'a', 'gameId': 0}, {'nickname': 'b', 'gameId': 0}], 'port': 24872, 'preferredGameId': 1, 'preferredGameName': 'Mario Kart 8 Deluxe', **k}
P = {'/list/': [f(), f(game_name='Tekken 3 "<b>é', player_count=2, has_password=True), f(connectable=False, game_name='Closed'), f(game_name='N/A')],
     '/v1/sessions': {'Titles': [{'titleId': '4D5307E6', 'name': 'Halo 3', 'sessions': [{'mediaId': '1', 'version': '1', 'players': [{'gamertag': 'Chief', 'gamerpic': 'u'}, {'gamertag': 'Arbiter', 'gamerpic': 'u'}], 'total': 16, 'host_presence': 'Slayer on Guardian', 'host_gamertag': 'Chief'}, {'players': [], 'total': 4, 'host_gamertag': '', 'host_presence': ''}]}], 'Metadata': {}},
     '/lobby': {'rooms': [room(name='Locked', hasPassword=True, port=2000, players=[]), room(), room(name='Home', address='192.168.0.1'), room(name='Old', netVersion=2), room(name='Local', address='127.0.0.1')]}}
heads = []; raw = {}; code = {}
class H(http.server.BaseHTTPRequestHandler):
    def log_message(s, *a): pass
    def do_GET(s):
        heads.append((s.path, s.headers.get('api-version'))); b = raw.get(s.path) or json.dumps(P[s.path], indent=2).encode()
        s.send_response(code.get(s.path, 200)); s.send_header('Content-Length', str(len(b))); s.end_headers(); s.wfile.write(b)
h = http.server.ThreadingHTTPServer(('127.0.0.1', 0), H); threading.Thread(target=h.serve_forever, daemon=True).start()
cfg = tmp + '/ps5cemu.json'; flag = tmp + '/open'; N = [0]
def con():
    N[0] += 1; p = subprocess.Popen([here + '/simcon', f'{tmp}/{N[0]}', '19400', '0'], env={**os.environ, 'RM_TEST': str(h.server_port), 'RM_FILE': cfg, 'RM_OPEN': flag}, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT); time.sleep(.4); return p
def api(path, **d): return json.load(urllib.request.urlopen(urllib.request.Request('http://127.0.0.1:19400/api/' + path, urlencode(d).encode() if d else None, {'X-LAN-Party': '1'}), timeout=8))
def look(w):
    api('rooms', game=w)
    for _ in range(80):
        s = api('rooms?which=' + w)
        if not s['busy']: return s
        time.sleep(.05)
print('\n-- emulator rooms'); p = con(); s = look('ra'); r = s['rooms']
check('RetroArch rooms, busiest first, only ones that can be joined', [x['name'] for x in r] == ['Tekken 3 b', 'Mario Kart 64'] and r[0]['locked'] and r[1]['host'] == 'Ann' and r[1]['game'] == 'Mupen64Plus-Next', r)
check('nobody\'s address is shown', '81.2.69' not in json.dumps(s)); s = look('x360'); r = s['rooms']
check('Xbox 360 sessions', [(x['name'], x['players'], x['max'], x['host']) for x in r] == [('Halo 3', 2, 16, 'Chief'), ('Halo 3', 1, 4, '')] and r[0]['game'] == 'Slayer on Guardian', r)
s = look('nx'); r = s['rooms']; check('Switch rooms, without home addresses or other versions', [x['name'] for x in r] == ['MK8 Europe', 'Locked'] and r[0]['players'] == 2 and r[0]['max'] == 8, r); check('asks the way the emulators do', ('/lobby', '1') in heads)
j = lambda **k: api('joinroom', **k).get('error', ''); A = '81.2.69.142:24872'; L = '81.2.69.142:2000'
check('says so without Playtendoh', 'Install Playtendoh' in j(addr=A))
side = {'gamesFolder': '/data/eden/roms "x" }', 'volume': 80, 'nxRoomHost': '', 'nxRoomPort': 24872, 'nxRoomName': '', 'nxRoomPassword': 'old', 'nxNickname': 'Me', 'coreOptions': {'a{': '}b\\"'}}
base = {'gamesFolder': 'x', 'n3ds': {**side, 'nxRoomHost': 'keep'}, 'switch': dict(side), 'switch2': {**side, 'nxRoomHost': 'keep2'}, 'games': {}}
def write(o): open(cfg, 'w').write(json.dumps(o, indent=4))
write(base); os.chmod(cfg, 0o666); check('Join picks the room in Playtendoh', j(addr=A) == ''); now = json.load(open(cfg)); want = json.loads(json.dumps(base)); want['switch'].update(nxRoomHost='81.2.69.142', nxRoomPort=24872, nxRoomName='MK8 Europe', nxRoomPassword='')
check('and changes nothing else', now == want and os.stat(cfg).st_mode & 0o777 == 0o666, now['switch'])
check('locked rooms ask for a password', 'needs a password' in j(addr=L)); j(addr=L, **{'pass': 'abc 1'}); check('which is passed on', json.load(open(cfg))['switch']['nxRoomPassword'] == 'abc 1' and json.load(open(cfg))['switch']['nxRoomPort'] == 2000)
keep = open(cfg).read(); check('odd passwords and unlisted rooms are refused', all(j(addr=a, **{'pass': q}) for a, q in ((L, 'a"b'), (L, 'a\\'), ('1.1.1.1:5', ''), ('"', '')))); open(flag, 'w').close(); check('not while Playtendoh is open', 'Close Playtendoh' in j(addr=A)); os.remove(flag)
check('the file was left alone', open(cfg).read() == keep)
for t in ('', '{', '{"switch":{"nxRoomHost":""}}', keep[:-30], keep + 'x', '[]', keep.replace('nxRoomPort', 'nxP')): open(cfg, 'w').write(t); assert j(addr=A), t; assert open(cfg).read() == t, t
check('damaged or unknown settings are never touched', True); p.kill()
p = con(); code['/lobby'] = 503; check('a list that is down says so', 'isn\'t answering' in look('nx')['trouble']); raw['/list/'] = b'<html>'; check('so does one that makes no sense', "couldn't be read" in look('ra')['trouble']); p.kill(); code.clear()
random.seed(5); good = {k: json.dumps(v).encode() for k, v in P.items()}
for i in range(25):
    for k in good:
        b = bytearray(good[k]); 
        for _ in range(random.randint(1, 12)): b[random.randrange(1, len(b))] = random.choice(b'{}[]",:\\\x00 a1')
        raw[k] = bytes(b[:random.randint(1, len(b))])
    p = con()
    for w in ('ra', 'x360', 'nx'): look(w)
    if p.poll() is not None: break
    p.kill(); o = p.stdout.read()
    if b'ERROR' in o or b'runtime error' in o: print(o.decode()[-900:]); break
else: i = 99
check('scrambled lists do no harm', i == 99); h.shutdown(); shutil.rmtree(tmp); print(f'\n{ok} passed, {bad} failed'); sys.exit(bad > 0)
