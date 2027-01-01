# Installing ANetCHECKERS

## 1. Copy the files

Unpack the archive for your system into a folder of its own, for example
`/sbbs/xtrn/anetcheckers/` (Linux, FreeBSD, macOS) or `C:\sbbs\xtrn\anetcheckers\` (Windows).

| Archive | Use on |
|---|---|
| `anetcheckers_v2.0.3_linux-x64-static.tar.gz` | 64-bit Linux (any distribution - no libraries needed) |
| `anetcheckers_v2.0.3_linux-arm64-pi.tar.gz` | Raspberry Pi 3 or newer running 64-bit Raspberry Pi OS, other ARM64 Linux |
| `anetcheckers_v2.0.3_win64.zip` | 64-bit Windows |
| `anetcheckers_v2.0.3_win32.zip` | 32-bit Windows, or if the 64-bit one won't start |
| `anetcheckers_v2.0.3_freebsd-x64.tar.gz` | 64-bit FreeBSD 14 or newer (no libraries needed) |
| `anetcheckers_v2.0.3_macos.tar.gz` | macOS 11 or newer, Apple silicon or Intel |

On Linux, make sure the program is executable: `chmod +x anetcheckers`.

The macOS program isn't signed with an Apple developer certificate. If macOS
refuses to open it after a download, run this once in its folder:
`xattr -d com.apple.quarantine anetcheckers`.

The door is best started **in its own folder** (the "start-up directory").
It creates a `data/` folder there; the BBS user the door
runs as needs write access to it.

## 2. Add it to your BBS

ANetCHECKERS reads a **DOOR32.SYS** drop file and talks to the caller's socket
through it. Pass the drop file with `-D`.

### Synchronet

**The quick way:** put the files in `xtrn/anetcheckers`, go to Synchronet's `exec`
directory and run (`./jsexec` on Linux and other Unix systems)

    jsexec install-xtrn.js ../xtrn/anetcheckers

or, as sysop while online, `;exec ?install-xtrn ../xtrn/anetcheckers`. It reads the
door's `install-xtrn.ini`, asks which section you want it in, and adds it with
the settings below. If ANetCHECKERS is already on your menu you don't need this:
just replace the program.

**By hand**, in SCFG > External Programs > Online Programs:

| Setting | Value |
|---|---|
| Name | `ANetCHECKERS` |
| Internal Code | `ACHECKRS` |
| Start-up Directory | `../xtrn/anetcheckers` |
| Command Line | `anetcheckers%. -D %f` |
| Multiple Concurrent Users | Yes |
| Native Executable/Script | Yes |
| BBS Drop File Type | DOOR32.SYS |
| Place Drop File In | Node Directory |

Synchronet turns `%.` into `.exe` on Windows and into nothing elsewhere.

Either way Synchronet runs a native door works: with the caller's socket
named in DOOR32.SYS, or with the door's standard input/output connected to
the caller (DOOR32.SYS then says comm type 0, handle -1, and ANetCHECKERS uses
stdio). Leave "Pause After Execution" off.

### Mystic

Menu command `D3` (DOOR32 door), data:
`/mystic/doors/anetcheckers/anetcheckers -D %Pdoor32.sys` (Windows: `anetcheckers.exe -D %Pdoor32.sys`)
with the door's folder as the working directory. On Linux some Mystic versions
only work with DOOR.SYS: use a `DD` command and `-D %Pdoor.sys` if DOOR32.SYS
gives a black screen.

### ENiGMA 1/2

```
anetcheckers: {
    module: abracadabra
    config: {
        name: ANetCHECKERS
        dropFileType: DOOR32
        cmd: /path/to/anetcheckers/anetcheckers
        args: [ "-D", "{dropFilePath}" ]
        cwd: /path/to/anetcheckers
        io: stdio
    }
}
```

It has to be `io: stdio`: with `io: socket`, callers see a blank screen.

### Other BBS software

Anything that writes DOOR32.SYS (or another drop file OpenDoors reads:
DOOR.SYS, DORINFO1.DEF, CHAIN.TXT, SFDOORS.DAT, ...) will work. Point `-D`
at the drop file. Some systems write DOOR32.SYS with comm type 2 and
handle -1 to mean "use standard input/output"; ANetCHECKERS recognizes that and
uses stdio instead of a socket.

## 3. Try it locally

    ./anetcheckers -L          (Windows: anetcheckers.exe -L)

starts a local session in your own terminal (an 80x24 or larger window).

## Several nodes

Nothing to set up. Every node shares the same folder, and callers on two nodes
can play each other live. With InterBBS set up they can play callers of other BBSes
the same way. Set "Multiple Concurrent Users" (or whatever your BBS
calls it) to Yes.

## Files

| File | What |
|---|---|
| `data/points.dat` | points, wins, draws and losses of every player |
| `data/saves/` | each caller's game against the computer |
| `data/games.dat` | matches between callers of this BBS |
| `data/daily.dat` | the Daily Challenge |
| `data/names.dat` | alias or real name; delete a caller's line and they're asked again |
| `data/players/` | each caller's display, sound and mouse settings |
| `hub/sync.json` | your private InterBBS credential, if you use score sharing |

Back up the folder and you have everything.

## Upgrading from 1.0

Replace the program and the docs and keep everything else. Points, names, saved
games and matches in progress carry over by themselves; so does score sharing.
`data/matches.dat` is read once and then renamed `data/matches.dat.done`.

## InterBBS leaderboards and matches (optional)

    ./anetcheckers -hub enroll "Your BBS Name"     (Windows: anetcheckers.exe -hub enroll "Your BBS Name")

See [INTERBBS_SETUP.md](INTERBBS_SETUP.md).

## The radio

In SyncTERM 2.0 a caller can turn on the A-Net radio in Options, instead of the
game's own music. It is off until they do. While it plays, the BBS sends that
caller about 12 KB a second, and it stops by itself on a line that is too slow.
To leave it out of your BBS, make a file `hub/radio.txt` with the word `off`.

## Requirements and notes

- Callers need an ANSI terminal of at least 80x24 with the CP437 character set.
- **HD** needs SyncTERM 1.10 or newer, or RGTerm, in an 80-column screen mode with
  8- or 9-pixel wide characters. Music needs SyncTERM 2.0 or RGTerm. Options says so when only the mode is wrong.
- Only what changes is sent, so a game is comfortable on a slow line.
- The caller's time limit is enforced by OpenDoors, and a caller who does
  nothing for ten minutes is sent back to the BBS. Every move is already saved.
