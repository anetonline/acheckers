#!/usr/bin/env python3
"""The match server, games that take turns: offers, whose move it is, endings, points, restarts, forgeries."""
import hashlib, hmac, json, os, sqlite3, sys, tempfile, threading, time, unittest, urllib.error, urllib.request
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'hub'))
import match_hub
SECRET = {'One': 'a' * 40, 'Two': 'b' * 40, 'Pi|pe': 'c' * 40, 'Banned': 'd' * 40}


class Hub:
    def __init__(self):
        self.dir = tempfile.TemporaryDirectory()
        peers = {b: {'secret': s} for b, s in SECRET.items()}; peers['Banned']['match_disabled'] = True
        open(self.dir.name + '/scores.json', 'w').write(json.dumps({'peers': peers})); self.start()

    def start(self):
        self.srv = match_hub.make_server({'port': 0, 'database': self.dir.name + '/m.sqlite', 'score_config': self.dir.name + '/scores.json'})
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()

    def stop(self):
        self.srv.shutdown(); self.srv.server_close()

    def sql(self, q, *a):
        d = sqlite3.connect(self.dir.name + '/m.sqlite'); r = d.execute(q, a).fetchall(); d.commit(); d.close(); return r


class Caller:
    def __init__(self, hub, bbs, player):
        self.hub, self.bbs, self.player, self.have, self.caller = hub, bbs, player, '', hashlib.sha256((bbs + player).encode()).hexdigest()

    def ask(self, op, secret=None, **more):
        d = dict(bbs=self.bbs, game='anetcheckers', op=op, timestamp=int(time.time()), player=self.player, caller=self.caller, ver=2, where='', have='', hold=0); d.update(more)
        b = json.dumps(d).encode(); sig = hmac.new((secret or SECRET[self.bbs]).encode(), b, hashlib.sha256).hexdigest()
        try:
            with urllib.request.urlopen(urllib.request.Request('http://127.0.0.1:%d/v1/match' % self.hub.srv.server_address[1], b, {'X-A-Net-Signature': sig}), timeout=20) as r:
                return r.status, json.loads(r.read())
        except urllib.error.HTTPError as e:
            return e.code, json.loads(e.read())

    def ok(self, op, **more):
        st, a = self.ask(op, **more); assert st == 200, (op, st, a); return a

    def all(self):
        a = self.ok('matches'); K = 'id side red redbbs black blackbbs state asker winner why counted draw since here say0 say1 moves'.split()
        l = [dict(zip(K, a['m%d' % i].split('|'))) for i in range(a['n'])]; assert all(len(a['m%d' % i].split('|')) == 17 for i in range(a['n'])); return l

    def find(self, who):
        a = self.ok('people'); return next((a['p%d' % i].split('|')[0] for i in range(a['people']) if a['p%d' % i].split('|')[2] == who), None)


class Turns(unittest.TestCase):
    def setUp(self):
        self.hub = Hub(); self.a, self.b, self.c = Caller(self.hub, 'One', 'Ann'), Caller(self.hub, 'Two', 'Ben'), Caller(self.hub, 'Two', 'Cy')
        for x in (self.a, self.b, self.c):
            x.ok('matches')

    def tearDown(self):
        self.hub.stop(); self.hub.dir.cleanup()

    def begin(self, a=None, b=None):
        a, b = a or self.a, b or self.b
        assert a.ok('offer', **{'with': a.find(b.player), 'red': 1})['done']
        i = next(m['id'] for m in b.all() if m['state'] == '0'); assert b.ok('answer', match=i, yes=1)['done']; return i

    def shuffle(self, i, n, a=None, b=None):
        for k in range(n):
            assert ((a or self.a), (b or self.b))[k & 1].ok('move', match=i, ply=k, text='c3-d4')['done']

    def test_who(self):
        self.assertIsNone(self.b.find('Cy')); self.assertIsNone(self.a.find('Ann')); self.assertTrue(self.a.find('Cy'))      # other BBSes only
        self.assertEqual(self.a.ask('matches', secret='x' * 40)[0], 401); SECRET['Nobody'] = 'n' * 40
        self.assertEqual(Caller(self.hub, 'Nobody', 'X').ask('matches')[0], 403); self.assertEqual(Caller(self.hub, 'Banned', 'X').ask('matches')[0], 403)
        for bad in (dict(timestamp=1), dict(player='a|b'), dict(player=''), dict(caller='zz'), dict(ver='2'), dict(hold=99), dict(where='../x'), dict(have=[1]), dict(where=None), dict(ver=True)):
            self.assertEqual(self.a.ask('matches', **bad)[0], 400, bad)
        for op, bad in (('move', dict(match='0' * 16, ply=0, text='c3-d4;')), ('move', dict(match='0' * 16, ply=-1, text='c3-d4')), ('say', dict(match='0' * 16, text='a|b')), ('offer', {'with': 'x', 'red': 1}), ('nuke', {}), ('answer', dict(match='0' * 16)), ('enter', {})):
            self.assertEqual(self.a.ask(op, **bad)[0], 400, op)
        p = Caller(self.hub, 'Pi|pe', 'Pip'); p.ok('matches'); self.assertEqual([x.split('|')[3] for k, x in self.a.ok('people').items() if k[0] == 'p' and k[1:].isdigit() and '|Pip|' in x], ['Pi/pe'])

    def test_offers(self):
        w = self.a.find('Ben')
        self.assertTrue(self.a.ok('offer', **{'with': w, 'red': 0})['done']); self.assertFalse(self.a.ok('offer', **{'with': w, 'red': 0})['done']); self.assertFalse(self.b.ok('offer', **{'with': self.b.find('Ann'), 'red': 0})['done'])      # one at a time
        m, = self.b.all(); self.assertEqual((m['red'], m['black'], m['side'], m['asker'], m['state']), ('Ben', 'Ann', '0', '1', '0'))
        self.assertFalse(self.a.ok('answer', match=m['id'], yes=1)['done']); self.assertFalse(self.c.ok('answer', match=m['id'], yes=1)['done']); self.assertFalse(self.b.ok('move', match=m['id'], ply=0, text='c3-d4')['done'])
        self.assertTrue(self.a.ok('answer', match=m['id'], yes=0)['done']); self.assertEqual(self.b.all(), [])
        self.assertFalse(self.a.ok('offer', **{'with': '0' * 20, 'red': 0})['done'])

    def test_moves(self):
        i = self.begin(); mv = lambda x, **k: x.ok('move', match=i, **k)['done']
        self.assertFalse(mv(self.b, ply=0, text='b6-a5')); self.assertFalse(mv(self.a, ply=1, text='c3-d4')); self.assertFalse(mv(self.c, ply=0, text='c3-d4'))
        self.assertTrue(mv(self.a, ply=0, text='c3-d4')); self.assertFalse(mv(self.a, ply=0, text='c3-d4')); self.assertFalse(mv(self.a, ply=1, text='c3-d4')); self.assertTrue(mv(self.b, ply=1, text='b6-a5'))
        self.assertEqual(self.a.all()[0]['moves'], 'c3-d4 b6-a5 ')
        self.hub.stop(); self.hub.start()                                                    # it survives a restart
        self.assertEqual(self.b.all()[0]['moves'], 'c3-d4 b6-a5 '); self.assertTrue(mv(self.a, ply=2, text='d4xb6xd8'))
        self.b.ok('say', match=i, text='ouch!'); self.assertEqual(self.a.all()[0]['say1'], 'ouch!')
        self.assertTrue(mv(self.b, ply=3, text='a7-b6', why=1, winner=0)); m = self.a.all()[0]; self.assertEqual((m['state'], m['winner'], m['why'], m['counted']), ('2', '0', '1', '1'))
        self.assertFalse(mv(self.a, ply=4, text='c3-d4')); self.assertFalse(self.b.ok('resign', match=i)['done'])
        self.a.ok('seen', match=i); self.assertEqual(self.a.all(), []); self.assertEqual(len(self.b.all()), 1); self.b.ok('seen', match=i); self.assertEqual(self.b.all(), [])

    def test_ends(self):
        i = self.begin(); self.shuffle(i, 4); self.a.ok('resign', match=i); m = self.b.all()[0]; self.assertEqual((m['winner'], m['why'], m['counted']), ('1', '100', '0'))      # too short to count
        for k in range(5):                                                                    # three a day count
            i = self.begin(); self.shuffle(i, 20); self.a.ok('resign', match=i); m = next(x for x in self.b.all() if x['id'] == i); self.assertEqual(m['counted'], '1' if k < 3 else '0')
        i = self.begin(self.a, self.c); self.shuffle(i, 20, self.a, self.c)
        self.a.ok('draw', match=i, yes=1); self.a.ok('draw', match=i, yes=1); self.assertEqual(self.c.all()[0]['state'], '1')                       # not with yourself
        self.c.ok('draw', match=i, yes=0); self.assertEqual(self.a.all()[0]['draw'], '-1'); self.a.ok('draw', match=i, yes=1); self.c.ok('draw', match=i, yes=1)
        m = next(x for x in self.c.all() if x['id'] == i); self.assertEqual((m['winner'], m['why'], m['counted']), ('2', '101', '1'))
        i = self.begin(self.a, self.c); self.shuffle(i, 21, self.a, self.c); self.assertFalse(self.a.ok('claim', match=i)['done'])
        self.hub.sql('UPDATE turns SET since=since-15*86400 WHERE id=?', i); self.assertFalse(self.c.ok('claim', match=i)['done']); self.assertTrue(self.a.ok('claim', match=i)['done'])

    def test_news(self):
        h = self.a.ok('matches')['hash']; t = time.time(); r = self.a.ok('matches', have=h, hold=1); self.assertTrue(r.get('same')); self.assertGreater(time.time() - t, .9)
        i = self.begin(); h = self.a.ok('matches', where=i)['hash']; got = []
        th = threading.Thread(target=lambda: got.append((time.time(), self.a.ok('matches', where=i, have=h, hold=8)))); th.start(); time.sleep(.4)
        t = time.time(); self.b.ok('matches', where=i); th.join(); self.assertLess(got[0][0] - t, 4); self.assertEqual(got[0][1]['m0'].split('|')[13], '2')      # they came to the same board
        self.b.ok('bye'); self.assertEqual(self.a.all()[0]['here'], '0')

    def test_rename(self):
        i = self.begin(); was = self.a.caller; self.a.caller, self.a.player = hashlib.sha256(b'new').hexdigest(), 'Anna'
        self.a.ok('rename', was=was); self.assertEqual((self.b.all()[0]['red'], self.a.all()[0]['id']), ('Anna', i)); self.assertTrue(self.b.find('Anna')); self.assertIsNone(self.b.find('Ann'))


if __name__ == '__main__':
    unittest.main()
