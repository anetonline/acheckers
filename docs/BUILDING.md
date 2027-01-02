# Building ANetCHECKERS

ANetCHECKERS is C99 with CMake. OpenDoors is vendored in `third_party/OpenDoors`
(a copy of https://github.com/RealDeuce/OpenDoors, commit `2325949`,
December 2026) and built as part of the project. The copy carries two fixes:
`patches/opendoors-telnet-cr.patch`, so Enter works with one press over a telnet
socket, and `patches/opendoors-send-stall.patch`, so a line that pauses for a
second doesn't lose output. Apply both with `git apply` if you swap in a fresh
OpenDoors.

## Everything at once (from Linux)

    util/build_all.sh
    util/make_release.sh 2.0.4

`build_all.sh` builds the four release targets below (skipping any whose
compiler isn't installed); `make_release.sh` strips and packages them, with
the docs, into `releases/anetcheckers_v2.0.4/`, plus a source archive.

Compilers used: `gcc`, `aarch64-linux-gnu-gcc`, `x86_64-w64-mingw32-gcc`,
`i686-w64-mingw32-gcc` (Debian/Ubuntu packages `gcc`,
`gcc-aarch64-linux-gnu`, `gcc-mingw-w64`).

The FreeBSD and macOS programs are built and played by GitHub
(`.github/workflows/build.yml`), which keeps them as `anetcheckers-freebsd` and
`anetcheckers-macos`. To package them too, before `make_release.sh`:

    gh run download RUN_ID -n anetcheckers-freebsd -D build-freebsd
    gh run download RUN_ID -n anetcheckers-macos -D build-macos
    chmod +x build-freebsd/anetcheckers build-macos/anetcheckers

## One target at a time

| Target | Commands |
|---|---|
| Native (development) | `cmake -S . -B build && cmake --build build` |
| Linux x86-64, static | `cmake -S . -B build-static -DCMAKE_EXE_LINKER_FLAGS=-static && cmake --build build-static` |
| Raspberry Pi / ARM64, static | `cmake -S . -B build-pi -DCMAKE_TOOLCHAIN_FILE=cmake/aarch64-toolchain.cmake -DCMAKE_EXE_LINKER_FLAGS=-static && cmake --build build-pi` |
| Windows 64-bit | `cmake -S . -B build-win -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-toolchain.cmake && cmake --build build-win` |
| Windows 32-bit | `cmake -S . -B build-win32 -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-i686-toolchain.cmake && cmake --build build-win32` |

The static Linux builds print a linker warning about `getpwuid` from inside
OpenDoors. It is harmless: OpenDoors only uses it to look up the local user
name in local mode.

## Things that matter

- **Windows must link `OpenDoors::StaticConsole`** (CMakeLists.txt does this).
  With plain `OpenDoors::Static` the program links but OpenDoors refuses to
  start in a console.
- **CP437 glyphs are written as `\xNN` escapes**, never typed as Unicode, so
  the binary sends single CP437 bytes. Every source file is plain ASCII.
- **Input is read with `GETIN_RAW`** and arrow-key escape sequences are
  decoded in `src/term.c`. OpenDoors' own translation mode copies every byte
  that arrives within 250 ms of an ESC into a 10-byte static buffer without a
  bounds check (`ODGetIn.c`, `szCurrentSequence`), which an ESC followed by a
  burst of keys overflows. ANetCHECKERS never uses that path.
- All screen output goes through one function (`scr_flush` in `src/term.c`),
  which never sends a bare line feed and never writes the bottom-right cell.

## Tests

    tests/play.py build-static/anetcheckers     calls it over a socket like a BBS and plays
    cmake -S . -B build-test -DAK_TESTING=ON && cmake --build build-test
    ctest --test-dir build-test

`ctest` checks the rules and the computer player, every daily puzzle, the match
file with many nodes at once, the match server, and whole matches between two
BBSes with the server going down in the middle. It needs Python 3 and `curl`.

## Art, sound and puzzles

Everything is drawn, synthesized or found by the programs in `tools/`, and the
results are in `src/`, so a normal build doesn't need them. To change something:
`tools/make_art.py`, `tools/make_sounds.py`, `tools/make_music.py` (Python 3
with NumPy and Pillow; the art also needs a C compiler and `cjxl` from libjxl).
`tools/make_puzzles.c` finds the daily puzzles in games the computer plays
against itself, and `tools/pack_puzzles.py` puts them in `src/puzzles.c`.
Every BBS must have the same puzzles, so they only change with a new version.

## The servers

`hub/match_hub.py` is the A-Net match server, for matches between BBSes. A-Net
runs it; a door finds it by itself. `"match_url"` in `hub/sync.json` names
another one. `tools/radio_cutter.py` cuts an Icecast stream into the short
pieces SyncTERM can play; `hub/radio.txt` names the address of another radio.

## Source layout

| File | What |
|---|---|
| `src/main.c` | OpenDoors set-up, main menu, new game, options |
| `src/play.c` | a game on the screen: computer, two players, daily, matches |
| `src/lobby.c`, `match.c`, `net.c` | matches: the page, the file behind it, and those between BBSes |
| `src/checkers.c`, `game.c` | legal moves, draws, reading and writing moves |
| `src/brain.c` | the computer player |
| `src/daily.c`, `puzzles.c` | the Daily Challenge |
| `src/board.c`, `stage.c`, `ui.c`, `hot.c` | the board and checkers, pictures, pages, mouse areas |
| `src/term.c`, `caps.c` | changed-cells-only output, keys and mouse; what the terminal can do |
| `src/snd.c`, `radio.c` | sounds, music and the A-Net radio |
| `src/points.c`, `leaders.c`, `saves.c`, `prefs.c`, `names.c`, `files.c` | points, leaderboards, saved games, settings, safe file writes |
| `src/scorehub.c` | InterBBS score sharing |
| `src/hd_data.c`, `sound_data.c`, `music_data.c` | generated by `tools/` |
