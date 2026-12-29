#!/usr/bin/env python3
"""A-Net Radio for doors: cuts an Icecast stream into short Ogg Vorbis pieces,
which a door hands to SyncTERM (or any terminal with its audio commands).

  python3 radio_cutter.py [--config radio-cutter.json]

Runs beside the radio, behind its web server.  It listens to a station only
while a door asks for it, as one listener however many callers there are.
Needs Python 3.8 or newer and ffmpeg, nothing else.

  GET /STATION/after/N   the next piece after number N (0: start), waiting for
                         it if need be:  NUMBER <tab> TITLE <newline> BASE64
                         204: nothing yet, ask again

radio-cutter.json, everything optional:
  {"listen": "127.0.0.1", "port": 3014, "kbps": 64, "status": "https://.../status-json.xsl",
   "stations": {"music": "https://.../mystream.mp3", "theatre": "https://.../mystream2.mp3"}}"""
import base64, json, re, subprocess, sys, threading, time, unicodedata, urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
CFG = {"listen": "127.0.0.1", "port": 3014, "kbps": 64, "status": "https://radio.a-net.online/status-json.xsl",
       "stations": {"music": "https://radio.a-net.online/mystream.mp3", "theatre": "https://radio.a-net.online/mystream2.mp3"}}
RATE = 44100; SECONDS = 4; BYTES = RATE * 4 * SECONDS       # exactly so many samples in each piece: that's why the joins can't be heard
KEEP = 5; START = 3; IDLE = 45; WAIT = 10; MOST = 300       # MOST: requests waiting at once

def clean(t):
    t = unicodedata.normalize('NFKD', t or '').encode('ascii', 'ignore').decode()
    t = re.sub(r'\.(mp3|ogg|flac|wav)$', '', re.sub(r'\s+', ' ', re.sub(r'[^ -~]', ' ', t)).strip(), flags=re.I)
    return re.sub(r'^\d{1,3}[ ._-]+(?=\D)', '', t)[:70]
class Station:
    def __init__(self, name, url):
        self.name, self.url, self.title = name, url, ''; self.pieces = []; self.asked = 0; self.running = False
        self.next = int(time.time()) // SECONDS; self.cv = threading.Condition()
    def encode(self, pcm):
        p = subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', '-f', 's16le', '-ar', str(RATE), '-ac', '2', '-i', 'pipe:0', '-map_metadata', '-1',
                            '-c:a', 'libvorbis', '-b:a', '%dk' % CFG['kbps'], '-f', 'ogg', 'pipe:1'], input=pcm, stdout=subprocess.PIPE, timeout=20)
        return base64.b64encode(p.stdout).decode() if p.returncode == 0 and p.stdout else ''
    def titles(self):
        while self.running:
            try:
                src = json.load(urllib.request.urlopen(CFG['status'], timeout=8))['icestats'].get('source', [])
                for s in src if isinstance(src, list) else [src]:
                    if s.get('listenurl', '').rsplit('/', 1)[-1] == self.url.rsplit('/', 1)[-1]: self.title = clean(s.get('title', ''))
            except Exception: pass
            for _ in range(20):
                if self.running: time.sleep(.5)
    def run(self):
        threading.Thread(target=self.titles, daemon=True).start()
        while time.time() - self.asked < IDLE:
            f = None
            try:
                f = subprocess.Popen(['ffmpeg', '-nostdin', '-hide_banner', '-loglevel', 'error', '-rw_timeout', '15000000', '-i', self.url, '-vn', '-f', 's16le', '-ar', str(RATE), '-ac', '2', 'pipe:1'], stdout=subprocess.PIPE)
                while time.time() - self.asked < IDLE:
                    pcm = f.stdout.read(BYTES)
                    if len(pcm) < BYTES: break
                    b = self.encode(pcm)
                    if b:
                        with self.cv: self.pieces = self.pieces[1 - KEEP:] + [(self.next, self.title, b)]; self.next += 1; self.cv.notify_all()
            except Exception as e: print(self.name, e, file=sys.stderr, flush=True)
            finally:
                if f: f.kill(); f.stdout.close(); f.wait()
            time.sleep(1)
        with self.cv: self.running = False; self.pieces = []; self.next += KEEP
    def after(self, n):
        with self.cv:
            self.asked = time.time()
            if not self.running: self.running = True; self.pieces = []; threading.Thread(target=self.run, daemon=True).start()
            if n >= self.next + 5: n = 0                     # from before a restart
            end = time.time() + WAIT
            while True:
                got = [p for p in self.pieces if p[0] > n]
                if got: return got[-START:][0] if not n else got[0]
                if time.time() >= end or not self.cv.wait(end - time.time()): return None
class Handler(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'; timeout = 30; stations = {}; waiting = threading.BoundedSemaphore(MOST)
    def reply(self, code, body=b''):
        self.send_response(code); self.send_header('Content-Type', 'text/plain; charset=us-ascii'); self.send_header('Content-Length', str(len(body))); self.send_header('Cache-Control', 'no-store'); self.end_headers(); self.wfile.write(body)
    def do_GET(self):
        m = re.fullmatch(r'(?:/doors)?/([a-z0-9]{1,20})/after/(\d{1,12})', self.path); s = self.stations.get(m.group(1)) if m else None
        if not s: return self.reply(404)
        if not self.waiting.acquire(blocking=False): return self.reply(503)
        try: p = s.after(int(m.group(2)))
        finally: self.waiting.release()
        self.reply(200, ('%d\t%s\n%s' % p).encode('ascii')) if p else self.reply(204)
    def log_message(self, *a): pass
def make_server(cfg):
    CFG.update(cfg); Handler.stations = {n: Station(n, u) for n, u in CFG['stations'].items()}
    ThreadingHTTPServer.daemon_threads = True; ThreadingHTTPServer.request_queue_size = 64
    return ThreadingHTTPServer((CFG['listen'], CFG['port']), Handler)
if __name__ == '__main__':
    if len(sys.argv) not in (1, 3) or (len(sys.argv) == 3 and sys.argv[1] != '--config'): sys.exit(__doc__)
    s = make_server(json.load(open(sys.argv[2])) if len(sys.argv) == 3 else {})
    print('A-Net Radio for doors on %s:%d, stations: %s' % (CFG['listen'], s.server_address[1], ', '.join(CFG['stations'])), flush=True); s.serve_forever()
