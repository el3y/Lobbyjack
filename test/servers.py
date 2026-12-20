#!/usr/bin/env python3
"""Tests the PC server list against stand-ins for the list server, game servers and CoD-x.
SPDX-License-Identifier: GPL-3.0-or-later"""
import http.server, json, os, shutil, socket, struct, subprocess, sys, tempfile, threading, time, urllib.request
from urllib.parse import urlencode
here = os.path.dirname(os.path.abspath(__file__)); tmp = tempfile.mkdtemp(); q = tmp + '/q'; os.mkdir(q); ok = bad = 0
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
def master(port):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM); s.bind(('127.0.0.1', port))
    while 1:
        d, a = s.recvfrom(2000); asked.append(d)
        if b'IW6 1 full empty' in d: s.sendto(OOB + b'getserversResponse\n' + b''.join(b'\\' + x for x in iw + [iw[0]]) + b'\\EOT', a)
        elif b' 68 ' in d:
            for x in q3: s.sendto(OOB + b'getserversResponse\\' + x + b'\\EOT\0\0\0', a)
for p in (20810, 27950): threading.Thread(target=master, args=(p,), daemon=True).start()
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
p = subprocess.Popen([here + '/simcon', tmp + '/c', '19300', '0'], env={**os.environ, 'SV_TEST': q}, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT); time.sleep(.5)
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
check('app still running', p.poll() is None); p.kill()
p = subprocess.Popen([here + '/simcon', tmp + '/d', '19300', '0'], stdin=subprocess.PIPE, stdout=subprocess.DEVNULL); time.sleep(.5); s = look('iw6'); check('no internet gives a clear message', s['trouble'] != '' and not s['servers'], s['trouble']); p.kill()
shutil.rmtree(tmp); print(f'\n{ok} passed, {bad} failed'); sys.exit(bad > 0)
