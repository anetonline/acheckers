#!/usr/bin/env python3
"""A-Net match server: two callers, on any two BBSes, play each other live.

It knows nothing about the games.  It introduces two coaches, keeps both picks
secret until both are in, passes each finished play from the home door to the
other one, remembers the last one for a caller who lost the line, and keeps the
record of who beat whom.  Same signed requests and enrollment as the lobby
(chat_hub.py); standard library only; HTTPS reverse proxy required.

  POST /v1/match  {"bbs","game","session","op","seq","timestamp", ...}
    enter  player caller team ver   -> waiting, match
    offer  on(0/1) team             -> waiting, match
    join   with(id) team            -> match
    poll   match turn need said     -> picks, in, play, says, idle, state   (answers when there is news)
    pick   match turn pick
    play   match turn data          (home only)
    say    match text
    result match score[2]           -> counted
    leave  [match]                  (in the middle of a match: it's lost)
    board                           -> board

Games in TURNS (checkers) take turns instead, and a match lasts as long as it
has to: it is in the database, and each caller comes by whenever they like.
Both doors play every move through for themselves.  Every request has
{"bbs","game","op","timestamp","player","caller","ver","where","have","hold"}
and gets all of that player's matches back, or just "same" when they are as
"have" (the last "hash") says, after waiting up to "hold" seconds for news.
    matches | people | offer with red | answer match yes | bye | rename was
    move match ply text [why winner] | say match text | draw match yes | seen match
    resign match | claim match     (no move from the other one for two weeks)
"""
import argparse, hashlib, hmac, ipaddress, json, re, secrets, sqlite3, time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Condition

GAMES = ('anetgridiron',)
TURNS = ('anetcheckers',)
TURN_OPS = ('matches', 'people', 'offer', 'answer', 'move', 'say', 'draw', 'resign', 'claim', 'seen', 'rename', 'bye')
RESIGNED, AGREED, AWAY = 100, 101, 102                        # why it ended; below 100: on the board
OPS = ('enter', 'offer', 'join', 'poll', 'pick', 'play', 'say', 'result', 'leave', 'board')


def enrollment(cfg):
    """(enrolled BBSes, score hub settings): the list is found the way the score hub finds it, beside its database, else beside its settings"""
    path = Path(cfg['score_config']).resolve(); scores = json.loads(path.read_text())
    near = lambda p: Path(p) if Path(p).is_absolute() else path.parent / p
    if scores.get('enrollment_database'):
        places = [near(scores['enrollment_database'])]
    else:
        places = [near(scores.get('database', 'scores.sqlite')).with_name('enrolled-peers.json'), path.parent / 'enrolled-peers.json']
    for p in places:
        try:
            return json.loads(p.read_text()), scores
        except FileNotFoundError:
            pass
    return {}, scores


def known(cfg):
    """how many BBSes could play: says whether the settings point at the right files, and shows no secret"""
    enrolled, scores = enrollment(cfg)
    names = set(enrolled) | set(scores.get('peers', {}))
    for g in scores.get('games', {}).values():
        if g.get('sharing'):
            names |= set(g.get('peers', {}))
    return len(names)


def make_server(cfg):
    db = sqlite3.connect(cfg.get('database', 'match.sqlite'), check_same_thread=False)
    db.execute('''CREATE TABLE IF NOT EXISTS results (id TEXT PRIMARY KEY, game TEXT, ended INTEGER, forfeit INTEGER,
      bbs0 TEXT, player0 TEXT, bbs1 TEXT, player1 TEXT, score0 INTEGER, score1 INTEGER, won INTEGER)''')
    db.execute('''CREATE TABLE IF NOT EXISTS turns (id TEXT PRIMARY KEY, game TEXT, ver INTEGER, bbs0 TEXT, caller0 TEXT, player0 TEXT, bbs1 TEXT, caller1 TEXT, player1 TEXT,
      state INTEGER, asker INTEGER, winner INTEGER, why INTEGER, counted INTEGER, draw INTEGER, seen0 INTEGER, seen1 INTEGER, since INTEGER, say0 TEXT, say1 TEXT, moves TEXT)''')
    db.execute('CREATE TABLE IF NOT EXISTS folk (game TEXT, bbs TEXT, caller TEXT, player TEXT, ver INTEGER, seen INTEGER, PRIMARY KEY (game, bbs, caller))')
    db.commit()
    here = {}                                                # (game, bbs, caller) -> [when, where]
    CLAIM = int(cfg.get('claim_days', 14)) * 86400
    news = Condition()
    people, matches = {}, {}                                 # session -> person, id -> match
    HOLD, GONE = float(cfg.get('hold', 2)), int(cfg.get('gone_seconds', 120))
    STALL, OFFER = int(cfg.get('stall_seconds', 90)), 20
    PAIR = int(cfg.get('counted_per_pair_per_day', 3))

    def peer(bbs):
        enrolled, scores = enrollment(cfg)
        p = enrolled.get(bbs) or scores.get('peers', {}).get(bbs)
        if p:
            return p
        for g in scores.get('games', {}).values():
            if g.get('sharing') and bbs in g.get('peers', {}):
                return g['peers'][bbs]
        return None

    def printable(v, most):
        return isinstance(v, str) and 1 <= len(v) <= most and all(32 <= ord(c) < 127 and c != '`' for c in v)

    def whole(v, lo, hi):
        return type(v) is int and lo <= v <= hi

    def finish(m, won, score, forfeit):
        """won: 0, 1 or -1; a pair's games count a few times a day, so nobody farms wins"""
        if m['state'] != 'on':
            return
        now = int(time.time()); a, b = m['who']; m['state'] = 'forfeit' if forfeit else 'over'; m['won'] = won; m['ended'] = now
        n = db.execute('''SELECT COUNT(*) FROM results WHERE game=? AND ended>? AND ((bbs0=? AND player0=? AND bbs1=? AND player1=?)
          OR (bbs0=? AND player0=? AND bbs1=? AND player1=?))''', (m['game'], now - now % 86400 - 1, a['bbs'], a['player'], b['bbs'], b['player'],
                                                                     b['bbs'], b['player'], a['bbs'], a['player'])).fetchone()[0]
        m['counted'] = n < PAIR and (m['plays'] >= 5 or not forfeit)
        if m['counted']:
            db.execute('INSERT OR IGNORE INTO results VALUES(?,?,?,?,?,?,?,?,?,?,?)', (m['id'], m['game'], now, int(forfeit), a['bbs'], a['player'], b['bbs'], b['player'], score[0], score[1], won)); db.commit()

    def tidy():
        now = time.time()
        for m in list(matches.values()):
            if m['state'] == 'on':
                late = [now - w['seen'] > GONE for w in m['who']]
                p = m['picks'].get(m['turn'], {})
                if len(p) == 1 and now - m['first'] > STALL:
                    late[1 - next(iter(p))] = True
                if all(late):
                    m['state'] = 'lost'; m['ended'] = now; m['won'] = -1; m['counted'] = False
                elif any(late):
                    finish(m, 0 if late[1] else 1, m['score'], True)
            elif now - m['ended'] > 600:
                del matches[m['id']]
        for sid, p in list(people.items()):
            if now - p['seen'] > GONE + 30:
                del people[sid]

    def waiting(me):                                         # flat: w0id, w0player, ... : the doors read them with a tiny parser
        now = time.time()
        l = [{'id': p['id'], 'player': p['player'], 'bbs': p['bbs'], 'team': p['team']} for p in people.values()
                if p['offer'] and p['game'] == me['game'] and p['ver'] == me['ver'] and now - p['seen'] < OFFER and (p['bbs'], p['caller']) != (me['bbs'], me['caller'])][:12]
        return {'waiting': len(l), **{f'w{i}{k}': v for i, x in enumerate(l) for k, v in x.items()}}

    def current(me):
        for m in matches.values():
            if m['state'] == 'on' and m['game'] == me['game']:
                for s in (0, 1):
                    if (m['who'][s]['bbs'], m['who'][s]['caller']) == (me['bbs'], me['caller']):
                        return m, s
        return None, 0

    def about(m, s):
        o = m['who'][1 - s]
        return {'match': m['id'], 'side': s, 'player': o['player'], 'bbs': o['bbs'], 'team0': m['teams'][0], 'team1': m['teams'][1], 'turn': m['turn'], 'seed': m['seed']}

    def board(game):
        t = {}
        for b0, p0, b1, p1, won in db.execute('SELECT bbs0,player0,bbs1,player1,won FROM results WHERE game=?', (game,)):
            for i, k in enumerate(((b0, p0), (b1, p1))):
                r = t.setdefault(k, [0, 0, 0]); r[2 if won < 0 else 0 if won == i else 1] += 1
        rows = sorted(t.items(), key=lambda x: (-(3 * x[1][0] + x[1][2]), x[1][1], x[0]))[:13]
        return {'board': len(rows), **{f'b{i}{k}': v for i, ((b, p), (w, l, d)) in enumerate(rows) for k, v in (('won', w), ('lost', l), ('tied', d), ('player', p), ('bbs', b))}}

    # ---- games that take turns ----
    COLS = ('id', 'game', 'ver', 'bbs0', 'caller0', 'player0', 'bbs1', 'caller1', 'player1', 'state', 'asker', 'winner', 'why', 'counted', 'draw', 'seen0', 'seen1', 'since', 'say0', 'say1', 'moves')
    OFFERED, ON, DONE = 0, 1, 2
    DAY, MOVES, OPEN = 86400, 9000, 20
    public = lambda game, bbs, caller: hashlib.sha256(f'{game}|{bbs}|{caller}'.encode()).hexdigest()[:20]      # names a player to others without giving away the caller

    def turns_ok(d):
        """raises, or answers False, for anything that isn't a proper request"""
        op = d['op']
        text = lambda v, most: printable(v, most) and '|' not in v and '\\' not in v
        if op not in TURN_OPS or not whole(d['timestamp'], 0, 2**53) or abs(time.time() - d['timestamp']) > 60:
            return False
        if not text(d['player'], 32) or not re.fullmatch('[0-9a-f]{64}', d['caller']) or not whole(d['ver'], 1, 999) or not whole(d.get('hold', 0), 0, 10):
            return False
        if not re.fullmatch('[0-9a-f]{0,16}', d.get('where', '')) or not re.fullmatch('[0-9a-f]{0,16}', d.get('have', '')):
            return False
        if op in ('answer', 'move', 'say', 'draw', 'resign', 'claim', 'seen') and not re.fullmatch('[0-9a-f]{16}', d['match']):
            return False
        if op == 'offer' and not (re.fullmatch('[0-9a-f]{20}', d['with']) and whole(d['red'], 0, 1)):
            return False
        if op in ('answer', 'draw') and not whole(d['yes'], 0, 1):
            return False
        if op == 'move' and not (whole(d['ply'], 0, 9999) and re.fullmatch('[a-h][1-8](?:[-x][a-h][1-8]){1,12}', d['text']) and whole(d.get('why', 0), 0, 9) and whole(d.get('winner', 2), 0, 2)):
            return False
        if op == 'rename' and not re.fullmatch('[0-9a-f]{64}', d['was']):
            return False
        return op != 'say' or text(d['text'], 63)

    def turns_put(m):
        db.execute('INSERT OR REPLACE INTO turns VALUES(%s)' % ','.join('?' * len(COLS)), [m[c] for c in COLS])

    def turns_of(game, bbs, caller):
        return [dict(zip(COLS, x)) for x in db.execute('SELECT * FROM turns WHERE game=? AND ((bbs0=? AND caller0=?) OR (bbs1=? AND caller1=?)) ORDER BY state=2, since DESC', (game, bbs, caller, bbs, caller))]

    def turns_end(m, winner, why):
        """like finish(): a game cut short isn't worth anything, and a pair's games count a few times a day"""
        now = int(time.time()); real = why < RESIGNED
        m.update(state=DONE, winner=winner, why=why, draw=-1, seen0=0, seen1=0, since=now)
        a, b = (m['bbs0'], m['player0']), (m['bbs1'], m['player1'])
        n = db.execute('''SELECT COUNT(*) FROM results WHERE game=? AND ended>? AND ((bbs0=? AND player0=? AND bbs1=? AND player1=?)
          OR (bbs0=? AND player0=? AND bbs1=? AND player1=?))''', (m['game'], now - now % DAY - 1, *a, *b, *b, *a)).fetchone()[0]
        m['counted'] = int(n < PAIR and (m['moves'].count(' ') >= 20 or (real and winner != 2)))
        if m['counted']:
            db.execute('INSERT OR IGNORE INTO results VALUES(?,?,?,?,?,?,?,?,?,?,?)', (m['id'], m['game'], now, int(why in (RESIGNED, AWAY)), *a, *b, int(winner == 0), int(winner == 1), winner if winner < 2 else -1))

    def is_here(game, bbs, caller):
        h = here.get((game, bbs, caller))
        return h if h and time.time() - h[0] < 45 else None

    def turns_list(game, bbs, caller):
        """flat, a line for each match, | between"""
        a, n = {}, 0
        for m in turns_of(game, bbs, caller):
            s = 0 if (m['bbs0'], m['caller0']) == (bbs, caller) else 1
            if (m['state'] == DONE and m['seen%d' % s]) or n >= 40:
                continue
            h = is_here(game, m['bbs%d' % (1 - s)], m['caller%d' % (1 - s)])
            a[f'm{n}'] = '|'.join(str(x) for x in (m['id'], s, m['player0'], m['bbs0'].replace('|', '/'), m['player1'], m['bbs1'].replace('|', '/'), m['state'], m['asker'], m['winner'], m['why'], m['counted'], m['draw'],
                                                   m['since'], (2 if h[1] == m['id'] else 1) if h else 0, m['say0'], m['say1'], m['moves']))
            n += 1
        return {'n': n, **a}

    def turns_people(game, bbs, ver):
        now = time.time(); l = []
        for b, c, p, seen in db.execute('SELECT bbs, caller, player, seen FROM folk WHERE game=? AND bbs<>? AND ver=? AND seen>? ORDER BY seen DESC LIMIT 200', (game, bbs, ver, now - 45 * DAY)):
            l.append((0 if is_here(game, b, c) else 1, -seen, public(game, b, c), p, b.replace('|', '/')))
        l.sort()
        return {'people': len(l), **{f'p{i}': f'{x[2]}|{1 - x[0]}|{x[3]}|{x[4]}' for i, x in enumerate(l)}}

    def turns_do(d, bbs):
        """what was asked for; True when it was done"""
        op, game, caller, now = d['op'], d['game'], d['caller'], int(time.time())
        mine = [m for m in turns_of(game, bbs, caller) if m['state'] != DONE]
        if op == 'rename':
            for s in '01':
                db.execute(f'UPDATE turns SET caller{s}=?, player{s}=? WHERE game=? AND bbs{s}=? AND caller{s}=?', (caller, d['player'], game, bbs, d['was']))
            db.execute('DELETE FROM folk WHERE game=? AND bbs=? AND caller=?', (game, bbs, d['was'])); return True
        if op == 'offer':
            to = next(((b, c, p) for b, c, p in db.execute('SELECT bbs, caller, player FROM folk WHERE game=? AND bbs<>? AND ver=?', (game, bbs, d['ver'])) if public(game, b, c) == d['with']), None)
            if not to or len(mine) >= OPEN or any(to[:2] in ((m['bbs0'], m['caller0']), (m['bbs1'], m['caller1'])) for m in mine):
                return False
            if sum(m['state'] == OFFERED for m in turns_of(game, to[0], to[1])) >= OPEN:
                return False
            me, red = (bbs, caller, d['player']), d['red']
            a, b = (me, to) if red else (to, me)
            turns_put(dict(zip(COLS, (secrets.token_hex(8), game, d['ver'], *a, *b, OFFERED, 0 if red else 1, 2, 0, 0, -1, 0, 0, now, '', '', '')))); return True
        m = next((x for x in turns_of(game, bbs, caller) if x['id'] == d.get('match')), None)
        if not m:
            return False
        s = 0 if (m['bbs0'], m['caller0']) == (bbs, caller) else 1
        ply = m['moves'].count(' ')
        if op == 'answer':                                   # or the asker takes it back
            if m['state'] != OFFERED or (d['yes'] and m['asker'] == s):
                return False
            if d['yes']:
                m.update(state=ON, since=now); turns_put(m)
            else:
                db.execute('DELETE FROM turns WHERE id=?', (m['id'],))
            return True
        if op == 'seen':
            if m['state'] != DONE:
                return False
            m['seen%d' % s] = 1; turns_put(m); return True
        if op == 'say':
            m['say%d' % s] = d['text']; turns_put(m); return True
        if m['state'] != ON:
            return False
        if op == 'move':
            if ply & 1 != s or ply != d['ply'] or len(m['moves']) + len(d['text']) >= MOVES:
                return False
            m['moves'] += d['text'] + ' '; m['since'] = now
            if m['draw'] != s:
                m['draw'] = -1
            if d.get('why'):
                turns_end(m, d['winner'], d['why'])
        elif op == 'draw':
            if d['yes'] and m['draw'] == 1 - s:
                turns_end(m, 2, AGREED)
            else:
                m['draw'] = s if d['yes'] else -1
        elif op == 'resign':
            turns_end(m, 1 - s, RESIGNED)
        elif op == 'claim':
            if ply & 1 == s or now - m['since'] < CLAIM:
                return False
            turns_end(m, s, AWAY)
        turns_put(m); return True

    def turns_serve(d, bbs):
        game, caller, now = d['game'], d['caller'], time.time(); who = (game, bbs, caller)
        if who not in here or now - here[who][0] > 600 or d['op'] == 'rename':
            db.execute('INSERT OR REPLACE INTO folk VALUES(?,?,?,?,?,?)', (*who, d['player'], d['ver'], int(now)))
            db.execute('DELETE FROM turns WHERE (state=2 AND since<?) OR (state=0 AND since<?) OR (state=2 AND seen0=1 AND seen1=1)', (now - 60 * DAY, now - 30 * DAY)); db.commit()
            for k in [k for k, v in here.items() if now - v[0] > 3600]:
                del here[k]
        was = here.get(who); here[who] = [now, d.get('where', '')]
        if not was or was[1] != here[who][1] or now - was[0] > 45:
            news.notify_all()
        if d['op'] == 'bye':
            here[who][0] = now - 60; news.notify_all(); return 200, {'ok': True, 'done': 1}
        if d['op'] == 'people':
            return 200, {'ok': True, 'done': 1, **turns_people(game, bbs, d['ver'])}
        good = 1
        if d['op'] != 'matches':
            good = int(turns_do(d, bbs)); db.commit(); news.notify_all()
        end = now + d.get('hold', 0)
        while True:
            l = turns_list(game, bbs, caller); h = hashlib.sha256(json.dumps(l).encode()).hexdigest()[:16]
            left = end - time.time()
            if h != d.get('have') or left <= 0:
                break
            news.wait(min(left, 2))
        return 200, {'ok': True, 'done': good, 'hash': h, 'now': int(time.time()), 'stamp': time.time_ns(), **({'same': 1} if h == d.get('have') else l)}

    class Handler(BaseHTTPRequestHandler):
        protocol_version = 'HTTP/1.1'

        def setup(self):
            super().setup(); self.connection.settimeout(15)

        def respond(self, status, obj):
            body = json.dumps(obj, separators=(',', ':')).encode()
            self.send_response(status)
            for k, v in (('Content-Type', 'application/json'), ('Content-Length', str(len(body))), ('Cache-Control', 'no-store'), ('X-Content-Type-Options', 'nosniff'), ('Connection', 'close')):
                self.send_header(k, v)
            self.close_connection = True
            try:
                self.end_headers(); self.wfile.write(body)
            except OSError:                                  # they hung up while they waited
                pass

        def do_GET(self):
            return self.respond(200, {'ok': True, 'service': 'a-net-match'}) if self.path == '/health' else self.respond(404, {'error': 'not found'})

        def do_POST(self):
            if self.path != '/v1/match':
                return self.respond(404, {'error': 'not found'})
            try:
                n = int(self.headers.get('Content-Length', '0'))
                if not 2 <= n <= 131072:
                    return self.respond(413, {'error': 'payload size'})
                raw = self.rfile.read(n); d = json.loads(raw); bbs, op = d['bbs'], d['op']
                turns = d['game'] in TURNS
                if turns:
                    if not (printable(bbs, 64) and turns_ok(d)):
                        raise ValueError()
                    op = 'turns'
                elif not printable(bbs, 64) or d['game'] not in GAMES or op not in OPS or not re.fullmatch('[0-9a-f]{32}', d['session']):
                    raise ValueError()
                if not turns and (not whole(d['seq'], 1, 2**53) or not whole(d['timestamp'], 0, 2**53) or abs(time.time() - d['timestamp']) > 60):
                    raise ValueError()
                if op == 'enter' and not (printable(d['player'], 32) and re.fullmatch('[0-9a-f]{64}', d['caller']) and whole(d['ver'], 1, 999)):
                    raise ValueError()
                if op in ('enter', 'offer', 'join') and not whole(d['team'], 0, 63):
                    raise ValueError()
                if not isinstance(d.get('match', ''), str) or not isinstance(d.get('with', ''), str):
                    raise ValueError()
                if op in ('poll', 'pick', 'play') and not whole(d['turn'], 0, 9999):
                    raise ValueError()
                if op == 'pick' and not whole(d['pick'], 0, 255):
                    raise ValueError()
                if op == 'play' and not re.fullmatch('[A-Za-z0-9+/=]{4,98304}', d['data']):
                    raise ValueError()
                if op == 'say' and not printable(d['text'], 70):
                    raise ValueError()
                if op in ('result', 'play') and not (len(d['score']) == 2 and all(whole(x, 0, 999) for x in d['score'])):
                    raise ValueError()
            except (KeyError, ValueError, TypeError, RecursionError):
                return self.respond(400, {'error': 'invalid request'})
            try:
                p = peer(bbs)
            except (OSError, ValueError):
                return self.respond(503, {'error': 'credential store unavailable'})
            address = ipaddress.ip_address(self.client_address[0])
            inside = lambda key: any(address in ipaddress.ip_network(c, strict=False) for c in p.get(key, []))
            if not p or p.get('match_disabled') or inside('blocked_ips') or (p.get('allowed_ips') and not inside('allowed_ips')):
                return self.respond(403, {'error': 'BBS denied'})
            secret = p.get('secret', '')
            if len(secret) < 32 or secret.startswith('REPLACE'):
                return self.respond(503, {'error': 'credential unavailable'})
            if not hmac.compare_digest(hmac.new(secret.encode(), raw, hashlib.sha256).hexdigest(), self.headers.get('X-A-Net-Signature', '')):
                return self.respond(401, {'error': 'signature'})
            with news:
                status, answer = turns_serve(d, bbs) if turns else self.serve(op, d, bbs)
            return self.respond(status, answer)

        def serve(self, op, d, bbs):
            now = time.time(); tidy(); me = people.get(d['session'])
            if me and (me['bbs'] != bbs or me['game'] != d['game'] or d['seq'] <= me['seq']):
                return 409, {'error': 'session conflict or replay'}
            if op == 'enter':
                if not me and sum(x['bbs'] == bbs for x in people.values()) >= 64:
                    return 429, {'error': 'session limit'}
                me = people[d['session']] = {'id': secrets.token_hex(8), 'bbs': bbs, 'game': d['game'], 'player': d['player'], 'caller': d['caller'], 'team': d['team'], 'ver': d['ver'], 'offer': False, 'seen': now, 'seq': d['seq']}
                m, s = current(me)
                if m:
                    m['who'][s] = me                         # back after a lost line
            if not me:
                return 409, {'error': 'enter first'}
            me['seen'], me['seq'] = now, d['seq']
            if op == 'board':
                return 200, {'ok': True, **board(me['game'])}
            if op in ('enter', 'offer', 'join'):
                m, s = current(me); me['team'] = d['team']
                if op == 'offer' and not m:
                    me['offer'] = bool(d.get('on')); news.notify_all()
                    if me['offer']:                          # wait a moment for somebody
                        end = now + HOLD
                        while not m and time.time() < end:
                            news.wait(end - time.time()); m, s = current(me)
                        me['seen'] = time.time()
                if op == 'join' and not m:
                    o = next((x for x in people.values() if x['id'] == d.get('with') and x['offer'] and x['game'] == me['game'] and x['ver'] == me['ver'] and now - x['seen'] < OFFER), None)
                    if not o or (o['bbs'], o['caller']) == (me['bbs'], me['caller']) or current(o)[0]:
                        return 200, {'ok': True, 'taken': 1, **waiting(me)}
                    s = 1; me['offer'] = o['offer'] = False
                    m = {'id': secrets.token_hex(16), 'game': me['game'], 'who': [o, me], 'teams': [o['team'], me['team']], 'turn': 0, 'seed': secrets.randbelow(2**30) + 1, 'picks': {}, 'first': 0,
                         'play': None, 'plays': 0, 'score': [0, 0], 'says': [], 'result': {}, 'state': 'on', 'won': -1, 'counted': False, 'ended': 0}
                    matches[m['id']] = m; news.notify_all()
                return 200, {'ok': True, **waiting(me), **(about(m, s) if m else {})}
            if op == 'leave' and not d.get('match'):
                people.pop(d['session'], None); return 200, {'ok': True}
            m = matches.get(d.get('match')); s = 0 if m and m['who'][0] is me else 1
            if not m or m['who'][s] is not me:
                return 410, {'error': 'no such match'}
            if op == 'leave':
                finish(m, 1 - s, m['score'], True); news.notify_all(); return 200, {'ok': True}
            if op == 'pick' and m['state'] == 'on' and d['turn'] == m['turn']:
                p = m['picks'].setdefault(m['turn'], {})
                if not p:
                    m['first'] = now
                p.setdefault(s, d['pick']); news.notify_all()             # no second thoughts
            elif op == 'play' and s == 0 and m['state'] == 'on' and d['turn'] == m['turn']:
                m['play'] = (m['turn'], d['data']); m['score'] = d['score']; m['turn'] += 1; m['plays'] += 1; m['picks'].pop(m['turn'] - 1, None); news.notify_all()
            elif op == 'say':
                m['says'].append((s, d['text'])); news.notify_all()
            elif op == 'result':
                m['result'][s] = d['score']
                if len(m['result']) == 2:
                    if m['result'][0] == m['result'][1]:
                        a, b = d['score']; finish(m, 0 if a > b else 1 if b > a else -1, d['score'], False)
                    elif m['state'] == 'on':
                        m['state'] = 'lost'; m['ended'] = now
                    news.notify_all()
            elif op == 'poll':
                said, need, end = d.get('said', 0), d.get('need'), now + HOLD
                other = lambda: (1 - s) in m['picks'].get(d['turn'], {})
                was = other()
                while time.time() < end and m['state'] == 'on' and len(m['says']) <= said and other() == was and not (need == 'picks' and len(m['picks'].get(d['turn'], {})) == 2) and not (need == 'play' and m['play'] and m['play'][0] >= d['turn']):
                    news.wait(max(.01, end - time.time()))
                me['seen'] = time.time()
            t, p = d.get('turn', m['turn']), m['picks'].get(d.get('turn', m['turn']), {})
            said = d.get('said', 0) if whole(d.get('said', 0), 0, 1 << 20) else 0
            a = {'ok': True, 'state': m['state'], 'turn': m['turn'], 'in': int((1 - s) in p), 'mine': int(s in p), 'idle': int(time.time() - m['who'][1 - s]['seen']), 'won': m['won'], 'counted': int(m['counted']),
                 'said': len(m['says'])}
            for i, (w, x) in enumerate(m['says'][said:][-6:]):
                a[f'say{i}'] = ('*' if w == s else ' ') + x
            if len(p) == 2:
                a['pick0'], a['pick1'] = p[0], p[1]
            if op == 'poll' and d.get('need') == 'play' and m['play'] and m['play'][0] >= d['turn']:
                a['playturn'], a['play'] = m['play']
            return 200, a

        def log_message(self, fmt, *args):
            pass

    class Server(ThreadingHTTPServer):
        daemon_threads = True
        request_queue_size = 64

    return Server((cfg.get('listen', '127.0.0.1'), int(cfg.get('port', 3022))), Handler)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(); parser.add_argument('--config', default='match-hub.json')
    parser.add_argument('--check', action='store_true', help='print how many BBSes it can see, and stop')
    args = parser.parse_args(); path = Path(args.config).resolve()
    config = json.loads(path.read_text())
    for key in ('database', 'score_config'):
        if not Path(config[key]).is_absolute():
            config[key] = str(path.parent / config[key])
    if args.check:
        print(known(config)); raise SystemExit(0)
    server = make_server(config); print('A-Net match server listening on', server.server_address, flush=True); server.serve_forever()
