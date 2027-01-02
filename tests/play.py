#!/usr/bin/env python3
"""Calls the door over a socket, the way a BBS does, and plays it.

    tests/play.py anetcheckers       plain ANSI: the computer, a hang-up and going on,
                                  the daily, every page, a win; two callers in a match;
                                  HD in every cell size, a screen mode without HD

HD is tested by answering the way SyncTERM 2.0 does.  Anything before the
program is run as a prefix: tests/play.py arch -x86_64 ./anetcheckers"""
import atexit, glob, os, re, select, shutil, socket, subprocess, sys, tempfile, time

APC, ST = b"\x1b_SyncTERM:", b"\x1b\\"
REV, VER = (b"1;333", b"RGTERM v1.17 (Linux)") if os.environ.get("PLAY_AS") == "rgterm" else (b"1;332", b"SyncTERM 1.10a") if os.environ.get("PLAY_AS") == "1.10" else (b"2;0", b"SyncTERM 2.0")      # who answers


class Call:
    live = []                                         # every caller's screen is read, whoever we wait for: a full one stops its door

    def __init__(self, cmd, hd=None, name="Tester", env=None):
        self.dir = tempfile.mkdtemp(prefix="checkers-play-")
        self.cwd = self.dir
        if hd:                                        # and from a long path: OpenDoors has room for 59 characters
            self.cwd = os.path.join(self.dir, "a-folder-with-a-long-name-" * 3)
            os.mkdir(self.cwd)
        self.name = name
        self.hd, self.raw, self.new, self.held, self.files = hd, b"", b"", b"", set()
        lis = socket.create_server(("127.0.0.1", 0))
        self.s = socket.create_connection(lis.getsockname())
        door, _ = lis.accept()
        lis.close()
        with open(os.path.join(self.cwd, "door32.sys"), "w") as f:
            f.write("2\n%d\n38400\nTEST\n1\n%s\n%s\n100\n120\n1\n1\n" % (door.fileno(), name, name))
        self.p = subprocess.Popen(cmd + ["-D", "door32.sys"], cwd=self.cwd, pass_fds=(door.fileno(),),
                                  env=dict(os.environ, **(env or {})))
        door.close()
        Call.live.append(self)

    def answer(self, d):
        """what SyncTERM 2.0 (or, without hd, a plain ANSI terminal) replies"""
        self.held += d
        out = b""
        while True:
            m = re.search(rb"\x1b\[([<>=?]?)([0-9;]*)([a-zA-Z])|\x1b_(.*?)\x1b\\", self.held, re.S)
            a = self.held.find(b"\x1b_")
            if a >= 0 and (not m or a < m.start()):
                self.held = self.held[a:]             # an APC still arriving
                break
            if not m:
                self.held = self.held[-40:]
                break
            pre, arg, end, apc = m.groups()
            self.held = self.held[m.end():]
            if end == b"n" and arg == b"6":
                out += b"\x1b[1;1R"
            elif end == b"n" and arg == b"5":
                out += b"\x1b[0n"
            elif not self.hd:
                continue
            elif end == b"c" and pre == b"":
                out += b"\x1b[=67;84;101;114;109;%sc" % REV
            elif end == b"c" and pre == b"<":
                out += b"\x1b[<0;1;2;3;4;6;7c"
            elif end == b"n" and pre == b"=" and arg == b"3":
                out += b"\x1b[=3;%d;%dn" % (self.hd[1], self.hd[0])
            elif end == b"t" and arg == b"16":
                if VER != b"SyncTERM 1.10a":               # it has no answer to this one
                    out += b"\x1b[6;%d;%dt" % (self.hd[1], self.hd[0])
            elif apc and apc.startswith(b"SyncTERM:"):
                part = apc.split(b";")
                if apc == b"SyncTERM:VER":
                    out += APC + b"VER;" + VER + ST
                elif apc == b"SyncTERM:Q;JXL":
                    out += b"\x1b[=1;1-n"
                elif apc == b"SyncTERM:Q;midi":
                    out += b"\x1b[=7;102;1n"
                elif apc == b"SyncTERM:Q;libsndfile":
                    out += b"\x1b[=7;100;1n"
                elif part[0] == b"SyncTERM:C" and part[1] == b"L":
                    have = [n for n in self.files if n == part[2]]
                    out += APC + b"C;L\n" + b"".join(n + b"\tx\n" for n in have) + ST
                elif part[0] == b"SyncTERM:C" and part[1] == b"S":
                    self.files.add(part[2])
        if out:
            self.s.sendall(out)

    def until(self, want, secs, what):
        """read until want (a regex on the text, or a function) is there"""
        end = time.time() + secs
        while time.time() < end:
            for c in [x for x in Call.live if x.s in select.select([y.s for y in Call.live], [], [], 0.1)[0]]:
                try:
                    d = c.s.recv(65536)
                except OSError:
                    d = b""
                if not d:
                    Call.live.remove(c)
                    if c is self and not (want() if callable(want) else re.search(want, self.text())):
                        self.fail("%s: the door hung up" % what)
                    continue
                c.raw += d
                c.new += d
                c.answer(d)
            if want() if callable(want) else re.search(want, self.text()):
                print("  ok:", what, flush=True)
                return
        self.fail("%s: not within %d seconds" % (what, secs))

    def text(self):
        t = re.sub(rb"\x1b_.*?\x1b\\", b"", self.new, flags=re.S)
        return re.sub(r"\s+", " ", re.sub(rb"\x1b\[[0-9;?=<>]*[A-Za-z]", b" ", re.sub(rb"\x1b\[[0-9;]*m", b"", t)).decode("cp437"))

    def key(self, k):
        self.new = b""
        self.s.sendall(k)

    def fail(self, why):
        print("FAILED:", why, "| program:", self.p.poll(), "\n last text:", self.text()[-1500:], flush=True)
        self.p.kill()
        sys.exit(1)

    def hang_up(self):
        if self in Call.live:
            Call.live.remove(self)
        self.s.close()
        try:
            rc = self.p.wait(20)
        except subprocess.TimeoutExpired:
            self.fail("still running 20 seconds after the caller hung up")
        if rc < 0:
            self.fail("killed by signal %d after the caller hung up" % -rc)
        print("  ok: ends after a hang-up, exit code", rc, flush=True)
        shutil.rmtree(self.dir, ignore_errors=True)

    def enter(self):
        self.until("Alias|alias|Play the computer", 30, "the name question or the main menu")
        if "Play the computer" not in self.text():
            self.key(b"\r")
            self.until("Play the computer", 30, "the main menu")


cmd = sys.argv[1:]
if not cmd:
    sys.exit(__doc__)
home = tempfile.mkdtemp(prefix="checkers-home-")          # the door keeps its data beside the program
atexit.register(shutil.rmtree, home, ignore_errors=True)
cmd[-1] = shutil.copy2(cmd[-1], home)
data = os.path.join(home, "data")
print(subprocess.run(cmd + ["--version"], check=True, capture_output=True, text=True).stdout.strip(), flush=True)


def old_save(name, pieces, level):                      # the way 1.0.2 wrote them
    v = 2166136261
    for b in name.encode():
        v = ((v ^ b) * 16777619) & 0xffffffff
    board = ["."] * 32
    for x in pieces.split():
        board[(int(x[1]) - 1) * 4 + "abcdefgh".index(x[0]) // 2] = x[2]
    os.makedirs(os.path.join(data, "saves"), exist_ok=True)
    with open(os.path.join(data, "saves", "%s-%08x.sav" % (name.lower(), v)), "w") as f:
        f.write("ANETCHECKERS 1\nplayer=%s\npos=%s r 0\ncolor=r\nlevel=%d\nply=9\n" % (name, "".join(board), level))


saves = os.path.join(os.path.dirname(os.path.abspath(sys.argv[-1])), "draw-saves")        # tests/draw_saves.c, when it's built
if os.path.exists(saves):
    print("the computer and a draw")
    os.makedirs(os.path.join(data, "saves"), exist_ok=True)
    subprocess.run([saves], cwd=home, check=True)
    for who, want in (("Ahead", "agreed"), ("Behind", "wants to play on")):        # it takes one when it's losing, not when it's winning
        c = Call(cmd, name=who)
        c.until("any key|ontinue|Play the computer", 20, "in")
        c.enter()
        c.key(b"C")
        c.until("PgUp: more", 15, "the game goes on, with more moves than fit")
        c.key(b"\x1b[5~")
        c.until("PgDn", 10, "the move list scrolled back")
        c.key(b"\x1b[6~")
        c.until("more", 10, "and forth")
        c.key(b"M")
        c.until("Offer a draw", 10, "the menu")
        c.key(b"O")
        c.until(want, 15, who + ": " + want)
        c.hang_up()
    shutil.rmtree(data)                               # its points aren't for the tests below

print("plain ANSI")
c = Call(cmd)
c.enter()
for key, want in ((b"L", "THIS BBS.*Nobody yet"), (b"O", "Display"), (b"M", "No matches yet")):
    c.key(key)
    c.until(want, 10, want)
    c.key(b"q")
    c.until("Play the computer", 10, "back")
c.key(b"P")
c.until("How strong", 10, "a new game")
c.key(b"1R\r")
c.until("Computer .Rookie", 15, "the board")
time.sleep(1)
c.key(b"c3e5")
c.until("can't|legal", 10, "a move that isn't one is refused")
time.sleep(1)
c.key(b"c3d4")
c.until("c3-d4.* [a-h][78654][-x][a-h]", 30, "a move, and the computer's")
time.sleep(4)
if b"\x1b_" in c.raw:
    c.fail("sent SyncTERM codes to a plain terminal")
c.hang_up()
c = Call(cmd)
c.enter()
c.key(b"C")
c.until("c3-d4", 15, "the game goes on after a hang-up")
time.sleep(1)
c.key(b"L")
c.until("Play the computer", 10, "back")
c.key(b"D")
c.until("Puzzle 1 of 3.*Win in 2 moves", 15, "the Daily Challenge")
c.key(b"L")
c.until("Play the computer", 10, "back")
c.key(b"q")
c.until("Thanks for playing", 10, "goodbye")
time.sleep(2)
if c.p.poll() is None:
    c.fail("still running after Quit")

print("a win, from a game saved by 1.0.2")
old_save("Winner", "c3r d4b f6b a1r", 2)
c = Call(cmd, name="Winner")
c.enter()
c.key(b"C")
c.until("d4|c3", 15, "the old game is there")
time.sleep(1)
c.key(b"c3g7")
c.until("You took them all! You win!", 20, "a double jump wins it")
time.sleep(1)
c.key(b"\r")
c.until(r"\+50 points: 50 in your career", 15, "50 points for beating Hard")
c.key(b"Q")
c.until("Play the computer", 15, "back")
c.hang_up()

print("the same player on two nodes")
old_save("Twice", "c3r d4b f6b a1r", 2)
a, b = Call(cmd, name="Twice"), Call(cmd, name="Twice")
a.enter()
b.enter()
a.key(b"C")
a.until("Computer", 15, "the game on the first node")
time.sleep(1)
b.key(b"C")
b.until("Computer", 15, "and on the second")
time.sleep(1)
a.key(b"c3g7")
a.until("ON ANOTHER NODE", 20, "the first one is told it moved on")
b.key(b"c3g7")
b.until("You took them all! You win!", 20, "the second one wins")
time.sleep(1)
b.key(b"\r")
b.until(r"\+50 points: 50 in your career", 15, "and is paid once")
a.key(b"q")
a.until("Play the computer", 10, "back")
if "Continue your game" in a.text():
    a.fail("the finished game came back")
a.key(b"P")
a.until("How strong", 10, "a new game on the first node")
a.key(b"1R\r")
a.until("Computer .Rookie", 15, "the board")
time.sleep(1)
a.key(b"c3d4")
a.until("c3-d4", 30, "is played as ever")
time.sleep(3)
a.hang_up()
b.hang_up()
c = Call(cmd, name="Twice")
c.enter()
c.key(b"C")
c.until("c3-d4", 15, "and is there after a hang-up")
c.hang_up()

print("two callers in a match")
a, b = Call(cmd, name="Alice"), Call(cmd, name="Bob")
a.enter()
b.enter()
a.key(b"M")
a.until("No matches yet", 10, "Alice's matches")
a.key(b"N")
a.until("Bob", 10, "Alice finds Bob")
a.key(b"b")
time.sleep(1)
a.key(b"\r")
a.until("Which side", 10, "Alice chooses a side")
a.key(b"R")
a.until("Bob is here now", 10, "the challenge is out")
b.until("challenges you", 20, "Bob is told")
b.key(b"M\r")
b.until("Alice challenges you", 10, "Bob looks at it")
b.key(b"A")
b.until("Their move", 15, "Bob is at the board")
a.until("Their move|Your move", 20, "Alice sees it is on")
a.key(b"\r")
a.until("Your move", 15, "Alice is at the board")
for who, other, move, shown in ((a, b, b"c3d4", "c3-d4"), (b, a, b"b6a5", "b6-a5"), (a, b, b"d4e5", "d4-e5"), (b, a, b"f6d4", "f6xd4")):
    time.sleep(1)
    other.new = b""
    who.key(move)
    other.until(shown + ".*Your move|Your move.*" + shown, 20, "%s's %s reaches %s" % (who.name, shown, other.name))
b.new = b""
a.key(b"M")
time.sleep(1)
a.key(b"R")
time.sleep(1)
a.key(b"Y")
a.until("You resigned", 15, "Alice resigns")
b.until("Alice.*resigned", 20, "and Bob sees it")
a.hang_up()
b.hang_up()
if "Bob\t0 " not in open(os.path.join(data, "points.dat")).read():
    sys.exit("FAILED: Bob's win isn't in the points file")
print("  ok: it's in the points file, worth nothing before move 10")

for cell in ((8, 16), (9, 16), (8, 14), (8, 8)):
    print("HD, %dx%d characters" % cell)
    c = Call(cmd, hd=cell, name="Hd%d%d" % cell)
    c.enter()
    if VER == b"SyncTERM 1.10a":                       # it has no MIDI
        c.until(lambda: time.sleep(3) or True, 9, "no music, and none sent")
        if b"QueueMIDI" in c.raw: sys.exit("FAILED: music sent to a SyncTERM 1.10")
    else:
        c.until(lambda: re.search(rb"QueueMIDI;", c.raw), 30, "with music")
    c.key(b"P")
    c.until("How strong", 10, "a new game")
    c.key(b"1R\r")
    c.until(lambda: b"SyncTERM:P;" in c.new and "Computer (Rookie" in c.text(), 60, "the board in pictures")
    if b"LoadPBM" not in c.raw:
        c.fail("no mask sent: SyncTERM ignores a JXL's alpha")
    c.hang_up()
print("a screen mode without HD")
c = Call(cmd, hd=(16, 16), name="Big")
c.enter()
c.key(b"P\r")
c.until("Computer .Easy", 20, "the board")
if b"SyncTERM:P;" in c.raw:
    c.fail("sent HD pictures anyway")
c.hang_up()
print("all passed")
