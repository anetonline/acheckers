#!/usr/bin/env python3
"""Whole matches between two BBSes, the door's own code at both ends and the real match server between:
   test_net.py NET_CALLER [GAMES]"""
import json, os, re, subprocess, sys, tempfile, time
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import test_match_hub as T
EXE, GAMES = os.path.abspath(sys.argv[1]), int(sys.argv[2]) if len(sys.argv) > 2 else 4
with tempfile.TemporaryDirectory() as top:
    hub = T.Hub(); port = hub.srv.server_address[1]
    for b in ('One', 'Two'):
        os.makedirs(f'{top}/{b}/hub'); os.makedirs(f'{top}/{b}/data')
        json.dump({'url': f'http://127.0.0.1:{port}', 'bbs': b, 'secret': T.SECRET[b]}, open(f'{top}/{b}/hub/sync.json', 'w'))
    run = lambda b, *a: subprocess.Popen([EXE, *a], cwd=f'{top}/{b}', stdout=subprocess.PIPE, text=True)
    want = {'Ann': [0, 0, 0, 0], 'Ben': [0, 0, 0, 0]}; run('Two', 'Ben').communicate(); reasons = set()
    for n in range(GAMES):
        at = [f'{top}/{q}/{f}' for q in ('One', 'Two') for f in ('gate', 'at', 'refused')]
        if n % 2: [open(f, 'w').close() for f in at if f.endswith('gate')]
        a, b = run('One', 'Ann', 'offer', 'Ben', 'rb'[n & 1], 'play'), run('Two', 'Ben', 'accept', 'play')
        if n % 2:                                                    # the server goes away with a move about to be made, and comes back
            def until(name):
                end = time.time() + 90
                while not any(os.path.exists(f) for f in at if f.endswith(name)):
                    assert time.time() < end, f'no {name}'; time.sleep(.02)
            until('at'); hub.stop(); [os.path.exists(f) and os.remove(f) for f in at]; until('refused'); time.sleep(3)
            [os.path.exists(f) and os.remove(f) for f in at]; hub.srv = T.match_hub.make_server({'port': port, 'database': hub.dir.name + '/m.sqlite', 'score_config': hub.dir.name + '/scores.json'}); T.threading.Thread(target=hub.srv.serve_forever, daemon=True).start()
        x, y = a.communicate(timeout=420)[0], b.communicate(timeout=420)[0]; print(x.strip().splitlines()[-1], '|', y.strip().splitlines()[-1], flush=True)
        r = [dict(re.findall(r'(\w+) (-?\d+)', z.split('over ', 1)[1].join(['over ', '']))) for z in (x, y)]
        assert a.returncode == b.returncode == 0 and all(q['over'] == '1' for q in r), (x, y)
        for k in ('why', 'winner', 'plies', 'points'): assert r[0][k] == r[1][k], (k, x, y)
        reasons.add(r[0]['why']); assert n % 2 == 0 or int(r[0]['refused']) + int(r[1]['refused']), 'the server was never missed'
        for who, q in zip(('Ann', 'Ben'), r):
            w = want[who]; o = 3 if q['winner'] == '2' else 1 if q['winner'] == q['side'] else 2; w[o] += 1; w[0] += 0 if o == 2 else int(q['points'])
    for b, who in (('One', 'Ann'), ('Two', 'Ben')):
        out = run(b, who, 'list', 'points', 'list').communicate()[0]; print(out.strip()); assert f'{who} has {want[who][0]}, {want[who][1]}-{want[who][2]}-{want[who][3]}' in out, want
    # a BBS that lies: it says its player won, but the moves say no
    c = T.Caller(hub, 'Pi|pe', 'Liar'); c.ok('matches'); a = run('One', 'Ann', 'offer', 'Liar', 'r'); a.communicate(); i = c.all()[0]['id']; c.ok('answer', match=i, yes=1)
    subprocess.run([EXE, 'Ann'], cwd=f'{top}/One'); T.Caller(hub, 'One', 'x')
    d = hub.sql('SELECT caller0 FROM turns WHERE id=?', i)[0][0]; s = T.Caller(hub, 'One', 'Ann'); s.caller = d; s.ok('move', match=i, ply=0, text='c3-d4')
    assert c.ok('move', match=i, ply=1, text='b6-a5', why=1, winner=0)['done']           # "Red won"
    before = want['Ann'][0]; out = run('One', 'Ann', 'list', 'points').communicate()[0]; print(out.strip()); assert f'Ann has {before},' in out and 'points 0' in out
    hub.stop(); hub.dir.cleanup()
print('matches between BBSes: all good')
