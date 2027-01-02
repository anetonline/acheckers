# ANetCHECKERS 2.0


**Checkers for BBS systems** - by StingRay, A-Net Online BBS


![ANetCHECKERS](docs/images/title.png)

| | |
|---|---|
| ![The board in HD](docs/images/board.png) | ![24-bit color](docs/images/board-24bit.png) |
| The board in HD (SyncTERM 1.10+, RGTerm) | The same game in 24-bit color |
| ![The Daily Challenge](docs/images/daily.png) | ![A match](docs/images/match.png) |
| The Daily Challenge | A live match between two BBSes |

- **Six computer players**, from Rookie to Master, with hints and take-backs in
  practice games.
- **Matches between callers, on your BBS or between BBSes:** live, or a move at a
  time over days, with chat.
- **Daily Challenge:** three winning shots to find, the same on every BBS.
- **InterBBS leaderboards** through the A-Net Score Hub: career, best day, and
  today's challenge.
- **HD board, music and sounds** in SyncTERM and RGTerm (HD from
  SyncTERM 1.10, music from 2.0); 24-bit, 256 and 16 colors
  everywhere else.
- **Live radio while you play:** SyncTERM callers can turn on A-Net's radio station.
- Mouse, arrows, or typed moves (`c3d4`). Legal moves and forced jumps are shown.
- **Every move is saved.** A dropped call loses nothing.
- One program, nothing else to install. Windows 32- and 64-bit, Linux x86-64,
  Raspberry Pi (ARM64), FreeBSD and macOS. DOOR32.SYS and every other drop file
  [OpenDoors](https://github.com/RealDeuce/OpenDoors) understands.

## Installing

Get the file for your system from the
[releases](https://github.com/anetonline/acheckers/releases), unpack it into a
folder of its own, and point your BBS at it:

    anetcheckers -D path/to/door32.sys
    anetcheckers -L                             try it in your own terminal
    anetcheckers -hub enroll "Your BBS Name"    join the leaderboards and matches (optional)

| Document | For |
|---|---|
| [docs/INSTALLATION.md](docs/INSTALLATION.md) | Sysops: Synchronet, Mystic, ENiGMA and others; upgrading |
| [docs/INTERBBS_SETUP.md](docs/INTERBBS_SETUP.md) | Sysops: scores and matches between BBSes, and what everything is worth |
| [docs/PLAYING.md](docs/PLAYING.md) | Players: moves, rules, matches |
| [docs/BUILDING.md](docs/BUILDING.md) | Building from source |

**Upgrading from 1.0:** replace the program. Points, saved games and matches in
progress carry over.

## What's new in 2.0.4

- **Wildcat! edition**: ANetCHECKERS can now run on Wildcat! Interactive Net Server
  too, in a terminal and in a web browser. Thanks to Scott Labrecque (Gnickel), Eat
  My Shorts!BBS, who made it. It's `anetcheckers_v2.0.2w_wildcat.zip` on the
  releases page.
- Draw offers are answered the right way round.
- The move list scrolls.
- If the list of players can't be read, the game says so and asks to try again,
  instead of taking the caller for somebody new.
- A file that can't be read for a moment (a backup, a virus scanner, another node)
  is tried again, and never replaced by an empty one. Players, scores and settings
  stay as they were.
- `THIRD-PARTY.txt` now lists everything built into the program.

## What's new in 2.0.3

- HD now works in SyncTERM 1.10a and in RGTerm too, not only in SyncTERM 2.0.
- Fixes for a player who is on two nodes at once: the newest call carries on, and the
  older one says so and stops. Nobody gets locked out.
- On a slow line a caller no longer misses out on HD, sound and music because the
  terminal's answer came late.

## What's new in 2.0.2

- **Faster:** each screen update goes out at once, instead of waiting for the caller's
  computer to confirm the one before.
- **Windows:** faster for callers. The game no longer draws everything a second time
  in the window on the BBS computer, so that window stays blank during a call.
- If the BBS gave the caller's speed as 0 in DOOR32.SYS, the game ran on the BBS
  computer's own screen and the caller saw nothing. It now goes to the caller.

## What's new in 2.0.1

- **Synchronet sysops can install it with one command**: the package now has an
  `install-xtrn.ini`. See [the install guide](docs/INSTALLATION.md). Thanks to Rob Swindell for
  suggesting it.

## What's new in 2.0

- New HD, 24-bit and 256-color boards, music, sounds and mouse.
- A new computer player with six levels (there were three).
- Matches are live when both players are on, with chat, and reach other BBSes.
- The Daily Challenge, and its InterBBS board.
- Games are saved after every move, not only when you ask.

Fixed:

- Resigning on purpose, over and over, no longer hands somebody points.
- A match can no longer be started, and claimed two weeks later, against a name
  that doesn't exist.
- The same position three times is now a draw in matches too.
- Hanging up no longer takes back a move you regret.
- Names that start with a digit can be challenged.
- The matches page shows all your matches, not just the first 15.

Never commit `hub/sync.json`, player data or `data/`.

## License

ANetCHECKERS is released under the MIT license, copyright (c) 2026 Jerry Reed
(StingRay): see [LICENSE](LICENSE). OpenDoors is under the GNU LGPL 2.1: see
[THIRD-PARTY.txt](THIRD-PARTY.txt). All art, music and sounds were made for this
game.
