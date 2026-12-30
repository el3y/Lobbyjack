#!/usr/bin/env python3
"""Tests the PC server list against stand-ins for the list server, game servers and CoD-x.
SPDX-License-Identifier: GPL-3.0-or-later"""
import http.server, json, os, shutil, socket, struct, subprocess, sys, tempfile, threading, time, urllib.request
from urllib.parse import urlencode
here = os.path.dirname(os.path.abspath(__file__)); tmp = tempfile.mkdtemp(); q = tmp + '/q'; os.mkdir(q); os.mkdir(q + '/wop'); ok = bad = 0
def check(n, c, i=''):
    global ok, bad; ok += bool(c); bad += not c; print(('PASS ' if c else 'FAIL ') + n + (f'   [{i}]' if i != '' else ''), flush=True)
OOB = b'\xff' * 4; asked = []
def game(port, code, name, clients, bots, extra='', lie=False):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(('127.0.0.1', port))
    def run():
        while 1:
            d, a = s.recvfrom(2000)
            if not d.lower().startswith(OOB + b'getinfo '): continue
            ch = 'wrong' if lie else d.split(b' ')[1].decode()
            g = f'\\gamename\\{code}' if code else ''
            s.sendto(OOB + f'infoResponse\n\\challenge\\{ch}{g}\\hostname\\{name}\\mapname\\mp_prisonbreak\\gametype\\{"war" if code else "4"}\\clients\\{clients}\\bots\\{bots}\\sv_maxclients\\18{extra}'.encode('latin1'), a)
    threading.Thread(target=run, daemon=True).start(); return struct.pack('>4BH', 127, 0, 0, 1, port)
iw = [game(41001, 'IW6', '^1Best ^7TDM "<b>|', 9, 3), game(41002, 'IW6', 'Locked', 2, 0, '\\isPrivate\\1'), game(41003, 'IW6', 'Empty', 4, 4), game(41004, 'S1', 'Wrong game', 5, 0), game(41005, 'IW6', 'Liar', 8, 0, lie=True)]
q3 = [game(41010, '', '^5CTF night', 7, 0, '\\g_needpass\\0\\g_humanplayers\\6'), game(41011, '', 'Second', 1, 0)]
wp = [game(41020, '', 'Pad Kitchen', 5, 0, '\\g_humanplayers\\3'), game(41021, '', 'Locked pad', 2, 0, '\\g_needpass\\1')]
def master(port):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(('127.0.0.1', port))
    while 1:
        d, a = s.recvfrom(2000); asked.append(d)
        if b'IW6 1 full empty' in d: s.sendto(OOB + b'getserversResponse\n' + b''.join(b'\\' + x for x in iw + [iw[0]]) + b'\\EOT', a)
        elif b' 68 ' in d:
            for x in q3: s.sendto(OOB + b'getserversResponse\\' + x + b'\\EOT\0\0\0', a)
        elif b'getservers WorldofPadman 72 full empty' in d: s.sendto(OOB + b'getserversResponse' + b''.join(b'\\' + x for x in wp) + b'\\EOT\0\0\0', a)
for p in (20810, 27950, 27955): threading.Thread(target=master, args=(p,), daemon=True).start()
ran = []; log = 'IW6 (Ghosts) detected\nloading'
class Other(http.server.BaseHTTPRequestHandler):  # something else on 8080
    def do_GET(s): s.send_response(404); s.end_headers()
    do_POST = do_GET
    def log_message(s, *a): pass
class Cod(Other):
    def do_GET(s):
        b = b'2.00\nbuild' if s.path == '/api/version' else log.encode(); s.send_response(200 if s.path.startswith(('/api/version', '/api/log')) else 404); s.send_header('Content-Length', str(len(b))); s.end_headers(); s.wfile.write(b)
    def do_POST(s):
        b = s.rfile.read(int(s.headers['Content-Length'])); good = s.headers.get('X-CoD-X') and s.path == '/api/run'; ran.append(b.decode()) if good else 0
        s.send_response(200 if good else 403); s.send_header('Content-Length', '2'); s.end_headers(); s.wfile.write(b'ok')
def serve(p, c): h = http.server.ThreadingHTTPServer(('127.0.0.1', p), c); threading.Thread(target=h.serve_forever, daemon=True).start(); return h
# Stands in for gameserve.rs: the HTTPS fallback the payload uses when a game's own
# master answers nothing. Only MW Remastered (H1) gets servers here. The names test
# the parser: a brace in a name, and a map object that also carries its own "name".
GS = b'{"success":true,"data":{"servers":[' \
     b'{"address":"9.9.9.9:28960","name":"{Clan} Night Crew","map":{"name":"mp_crash","display":"Crash"},"players":{"current":8,"max":18}},' \
     b'{"address":"8.8.8.8:28961","name":"HQ 24/7","map":{"name":"mp_backlot","display":"Backlot"},"players":{"current":2,"max":12}},' \
     b'{"address":"7.7.7.7:28962","name":"^1Bad \\"q\\" \\\\ name","map":{"display":"A\\"b"},"players":{"current":1,"max":-5}},' \
     b'{"address":"6.6.6.6:0","name":"No port","players":{"current":50,"max":50}},' \
     b'{"address":"5.5.5.5:28963","name":"Huge","players":{"current":123456789,"max":18}}]}}'
class Gs(Other):
    def do_GET(s):
        b = GS if 'game=H1' in s.path else b'{"data":{"servers":[]}}'
        ok = s.path.startswith('/api/v1/servers'); s.send_response(200 if ok else 404)
        s.send_header('Content-Length', str(len(b))); s.end_headers(); s.wfile.write(b if ok else b'')
gs = serve(18090, Gs)
p = subprocess.Popen([here + '/simcon', tmp + '/c', '19300', '0'], env={**os.environ, 'SV_TEST': q, 'RM_TEST': '18090'}, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT); time.sleep(.5)
def api(path, **d):
    r = urllib.request.Request('http://127.0.0.1:19300/api/' + path, urlencode(d).encode() if d else None, {'X-LAN-Party': '1'}); return json.load(urllib.request.urlopen(r, timeout=8))
def look(g):
    api('servers', game=g)
    for _ in range(80):
        s = api('servers?game=' + g)
        if not s['busy']: return s
        time.sleep(.1)
print('\n-- PC servers'); s = look('iw6'); n = [v['name'] for v in s['servers']]
check('Ghosts list shows real servers, busiest first', n == ['Best TDM b', 'Locked', 'Empty'], n); check('bots are not counted as players', s['servers'][0]['players'] == 6 and s['servers'][2]['players'] == 0)
check('other games and fake replies are ignored', 'Wrong game' not in n and 'Liar' not in n); check('asks the list the way CoD-x does', asked[0] == OOB + b'getservers IW6 1 full empty')
# MW Remastered's master answers nothing here, so the list falls back to gameserve.rs.
h = look('h1'); hn = [v['name'] for v in h['servers']]
check('falls back to the HTTPS list when the master is silent', hn == ['Huge', '{Clan} Night Crew', 'HQ 24/7', "Bad 'q' / name"], hn)
check('the fallback keeps the real server name, not the map name', h['servers'][1]['name'] == '{Clan} Night Crew' and h['servers'][1]['players'] == 8 and h['servers'][1]['max'] == 18, h['servers'][1])
check('the fallback reads the map and address', h['servers'][1].get('map') == 'Crash' and h['servers'][1]['addr'] == '9.9.9.9:28960', h['servers'][1])
check('quotes and backslashes in a web name cannot break the list', h['servers'][3]['name'] == "Bad 'q' / name" and h['servers'][3]['map'] == "A'b" and h['servers'][3]['max'] == 0, h['servers'][3])
check('a web server with no port is dropped, and silly player counts are capped', 'No port' not in hn and h['servers'][0]['players'] == 999, h['servers'][0])
j = lambda **k: api('play', **k).get('error', '')
check('a server can be picked before the game starts', j(game='iw6', addr='127.0.0.1:41001') == '' and api('servers?game=iw6')['waiting'] == 'Best TDM b')
check('only the game it is for shows it', api('servers?game=s1')['waiting'] == ''); api('forget', x=1); check('and can be cancelled', api('servers?game=iw6')['waiting'] == '')
j(game='iw6', addr='127.0.0.1:41003'); j(game='iw6', addr='127.0.0.1:41001'); early = serve(18081, Cod); time.sleep(1.2); check('waits while the game is still loading', ran == [])
log = 'S1 (Advanced Warfare) detected\nfirst game frame at 3.1 s'; time.sleep(1.2); check('is not sent to the other Call of Duty', ran == [])
log = 'IW6 (Ghosts) detected\n[boot] first game frame at 3.1 s'; time.sleep(1.5); check('joins once at the menus, and only the last pick', ran == ['connect 127.0.0.1:41001'], ran)
check('then stops waiting', api('servers?game=iw6')['waiting'] == ''); early.shutdown(); early.server_close(); ran.clear()
serve(18080, Other); serve(18081, Cod); check('Join reaches CoD-x past another app on 8080', j(game='iw6', addr='127.0.0.1:41001') == '' and ran == ['connect 127.0.0.1:41001'], ran)
check('locked server asks for a password', 'needs a password' in j(game='iw6', addr='127.0.0.1:41002')); j(game='iw6', addr='127.0.0.1:41002', **{'pass': 'abc_1'}); check('password is passed on', ran[-1] == 'connect 127.0.0.1:41002 abc_1')
k = len(ran); e = [j(game='iw6', addr='127.0.0.1:41001;quit'), j(game='iw6', addr='8.8.8.8:1'), j(game='iw6', addr='127.0.0.1:41002', **{'pass': 'x;unlockall'})]; check('extra commands cannot be slipped in', all(e) and len(ran) == k)
s = look('q3'); check('Quake list works in several parts', [v['name'] for v in s['servers']] == ['CTF night', 'Second'] and s['servers'][0]['players'] == 6 and s['servers'][0]['mode'] == 'Capture the flag', s['servers'][0]['mode'])
f = q + '/cmdline.txt'; check('Quake join is prepared', j(game='q3', addr='127.0.0.1:41010') == '' and open(f).read() == '+connect 127.0.0.1:41010\n')
p.stdin.write(b'quake\n'); p.stdin.flush(); time.sleep(.4); check('and cleared once Quake runs', not os.path.exists(f))
open(f, 'w').write('+set com_hunkmegs 512\n'); check("a player's own start-up file is left alone", 'own cmdline' in j(game='q3', addr='127.0.0.1:41010') and 'hunkmegs' in open(f).read())
s = look('wop'); wn = [v['name'] for v in s['servers']]
check('World of Padman has its own list, asked for by name and protocol', wn == ['Pad Kitchen', 'Locked pad'] and s['servers'][0]['players'] == 3, s['servers'])
check('with its own game modes', s['servers'][0]['mode'] == 'Last pad standing', s['servers'][0]['mode'])
w = q + '/wop/cmdline.txt'; check('a Padman join goes to its own folder, not Quake\'s', j(game='wop', addr='127.0.0.1:41020') == '' and open(w).read() == '+connect 127.0.0.1:41020\n' and 'hunkmegs' in open(f).read())
check('a passworded Padman server is left to the game', 'inside the game' in j(game='wop', addr='127.0.0.1:41021'))
p.stdin.write(b'quake\n'); p.stdin.flush(); time.sleep(.3); check('Quake starting does not clear Padman\'s file', os.path.exists(w))
p.stdin.write(b'padman\n'); p.stdin.flush(); time.sleep(.3); check('Padman starting does', not os.path.exists(w))
fav = lambda **k: api('favourite', **k).get('error', '')
s = look('iw6'); check('servers joined before are marked', all(v['recent'] == 1 and v['fav'] == 0 for v in s['servers']) and all(v['recent'] == 0 for v in api('servers?game=q3')['servers'][1:]), [(v['name'], v['recent']) for v in s['servers']])
check('a favourite goes above it', fav(game='iw6', addr='127.0.0.1:41003', on=1) == '' and [(v['name'], v['fav']) for v in api('servers?game=iw6')['servers']][0] == ('Empty', 1))
check('only a listed server can be made a favourite', 'Refresh' in fav(game='iw6', addr='8.8.8.8:1', on=1) and 'Unknown' in fav(game='zz', addr='127.0.0.1:41003', on=1))
check('favourites are kept per game', all(v['fav'] == 0 for v in api('servers?game=wop')['servers']))
sv = open(tmp + '/c/servers.txt').read(); check('and saved to a file', 'f iw6 127.0.0.1:41003 Empty' in sv and 'r wop 127.0.0.1:41020 Pad Kitchen' in sv, sv)
check('a favourite can be taken off again', fav(game='iw6', addr='127.0.0.1:41003', on=0) == '' and api('servers?game=iw6')['servers'][0]['fav'] == 0 and 'f iw6' not in open(tmp + '/c/servers.txt').read())
for a in ('41001', '41002', '41003', '41001'): j(game='iw6', addr='127.0.0.1:' + a, **{'pass': 'x'})
check('only the last three joined are kept, newest first', [l.split()[2][-5:] for l in open(tmp + '/c/servers.txt').read().splitlines() if l.startswith('r iw6')] == ['41001', '41003', '41002'], open(tmp + '/c/servers.txt').read())
sm = api('summary'); check('the tabs can show how busy each game is', sm['iw6'] == {'players': 8, 'servers': 2, 'known': 1} and sm['wop']['players'] == 5 and 't7' not in sm, sm)
check('app still running', p.poll() is None); p.kill()
open(tmp + '/c/servers.txt', 'w').write('f iw6 127.0.0.1:41001 Best "x"\\ \nx bad line\nf zz 1.2.3.4:5 n\nf iw6 notanaddress n\n' + 'f q3 127.0.0.1:41011 ' + 'L' * 300 + '\n')
p = subprocess.Popen([here + '/simcon', tmp + '/c', '19300', '0'], env={**os.environ, 'SV_TEST': q, 'RM_TEST': '18090'}, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT); time.sleep(.5)
s = look('iw6'); check('favourites come back after a restart, and a hand-edited file is read safely', s['servers'][0]['name'] == 'Best TDM b' and s['servers'][0]['fav'] == 1 and look('q3')['servers'][0]['name'] == 'Second', s['servers'][0])
check('app still running after that', p.poll() is None); p.kill()
p = subprocess.Popen([here + '/simcon', tmp + '/d', '19300', '0'], stdin=subprocess.PIPE, stdout=subprocess.DEVNULL); time.sleep(.5); s = look('iw6'); check('no internet gives a clear message', s['trouble'] != '' and not s['servers'], s['trouble']); p.kill()
shutil.rmtree(tmp); print(f'\n{ok} passed, {bad} failed'); sys.exit(bad > 0)
