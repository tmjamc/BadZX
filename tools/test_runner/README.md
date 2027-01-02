# Test runner

A console program that runs BadZX's emulation without a window: it loads each test of a list, runs it for a number of
frames and saves the screen. It's used to check the emulation against the test programs of the ZX Spectrum community.

## Build

The target isn't part of the normal build:

```
cmake --build build/x64-release --target test_runner
```

On Linux (GCC or Clang, CMake 3.28 or newer, Ninja and the X11 headers: `xorg-dev` on Ubuntu) it gives the same screens. On macOS the preset is `macos-release`:

```
cmake --preset linux-release
cmake --build build/linux-release --target test_runner
```

## Quick check

The target `quick_check` runs `quick.txt`, a few seconds long and only with files of the repository, and compares its screens with
`quick_expected.txt` (their SHA-256). GitHub builds BadZX on Windows and Linux and the test runner on Windows, Linux and macOS on every push,
and runs this check on each one (`.github/workflows/build.yml`). After a change that must alter the screens, copy the
`quick_expected.txt` of the `quick_check` folder of the build over the one here.

```
cmake --build build/x64-release --target quick_check
```

## Use

```
test_runner <list file> <tests folder> <output folder>
```

Each line of the list is `model | frames | file | events`, with the file relative to the tests folder. A path inside a
zip works, as in the emulator (`pack.zip\folder\test.tap`). The list is UTF-8.

- **model:** `16k`, `48k`, `128k`, `plus2`, `plus2a`, `plus3`, `inves`, `pentagon` or `scorpion`. Tapes are loaded with the
  `LOAD ""` snapshot of the model, with the instant (unless `NOINSTANT`) and fast loading on. The snapshots (`.z80`, `.sna`, `.szx`, `.sp`, `.sem`) use their own model. An `.rzx` lists its blocks and plays the recording until its end (or the frames of the line), then prints whether it finished or lost sync (the frame, and the INs read and recorded).
  Disks run on the Pentagon (`.trd`, `.scl`; on the Scorpion in the lines of `scorpion`) or the +3 (`.dsk`), whatever the model of the line, and start as in the
  emulator with "Auto load media". They are only changed in memory. After the run a `Disk:` line prints how many frames the
  drive worked, the last track it reached and a checksum of the state of the controller, the CPU and the RAM along the run.
- **events** (optional, separated by spaces):
  - `frame:KEY` holds a key for 5 frames. Keys joined with `+` are pressed together (`100:CS+SPACE`). Keys: `A`-`Z`,
    `0`-`9`, `ENTER`, `SPACE`, `CS` (Caps Shift) and `SS` (Symbol Shift).
  - `frame:SHOT` saves a screenshot at that frame.
  - `frame:RESET` resets the machine at the start of that frame.
  - `NOSCROLL` keeps SCR-CT (23692) at 255, so the ROM never stops at `scroll?`.
  - `KEMPSTON` connects a Kempston joystick to joystick 1. Without it there is no joystick interface, and its port returns
    the floating bus, as on a Spectrum without one.
  - `NARROWINK` turns the narrower ink pixels of the ULA on. They are off by default, so the pictures have only the colours of
    the palette.
  - `LATE` turns the late timings of the 16K, 48K, 128K and +2 on. They are off by default.
  - `ULAPLUS` enables ULAplus. Without it its ports are ordinary ones, as on a Spectrum without it.
  - `NOINSTANT` turns the instant tape load off, for the tests that time the ROM loader.
  - `RESAVE` saves the state as `.z80` right after loading the test (into the output folder) and loads it again, to
    test the snapshot writer. `RESAVESNA` does the same with `.sna`.
  - `ROM` loads the file (16K, any name, also inside a zip) as the first ROM of the model instead of a tape or a
    snapshot, and the machine starts from it as after a reset.
  - `RECORD` records the test as `.rzx` (into the output folder) from the start. After the last frame it plays the file
    back and prints whether it finished and whether the state it ends in (registers, T-state, paging and RAM) is the
    one the recorded run ended in. Not with `NOSCROLL`, which writes the memory without the CPU. The Inves can't be
    recorded.
  - `SAVETAPE` keeps what the test saves on tape as `.saved.tap` (into the output folder) and lists its blocks at the end.
    `frame:INSERT` inserts that file, to load it again.
  - `frame:NEWDISK` inserts an empty disk in drive A. `frame:SAVEDISK` saves the disk that is there as `.saved.trd` or
    `.saved.dsk` (into the output folder), shows its checksum and inserts that file.
  - `frame:MAGIC` presses the Magic button of the Scorpion, which opens its monitor.
  - `frame:BOOKMARK` inserts a bookmark in the recording. The file is also played from each bookmark.
  - `frame:CUT500` goes back to the frame 500 of the recording and records again from there. `frame:UNDO` undoes the last one, or
    does it again, and goes on recording at the end.
  - `frame:TAKEOVER`, in a test that plays an `.rzx`, goes on recording from that frame, as `RECORD`.
  - `FINISH`, in a test that records, also writes the small copy of the recording, as `.finished.rzx`, plays it and compares the
    state it ends in.
  - `REWIND` goes back, at the end of the test, to 8 of the states of its last minute, runs each one to the end again with the same keys, and
    compares the machine, the tape and the picture. It draws each of them as the app does with F6, and checks that this, and returning to the end, change
    nothing, nor the contents of the first disk.
  - `SEEK`, in a test that plays or records an `.rzx`, goes to 64 frames of the recording, back and forward, and compares the
    machine and the picture of each one with those of a run that never goes back, and the end with the one of a normal run. Then it does it again as soon as the
    file is opened, from the states it has: there only what a `.z80` has must be the same.

For every test the output folder gets:

- a `.png` of the screen after the last frame (and one per `SHOT`), with the border;
- a `.txt` with the text of that screen, read with the font of the 48K ROM (`?` for the cells that don't match);
- a `.log` with every line of text that appeared on the screen, in order, so the results that scroll away are kept.

## Lists

- `quick.txt`: the quick check, see above. Its paths are relative to `src/resources`.
- `z80_cpu.txt`: the Z80 instruction tests, a few minutes in all.
- `z80_long.txt`: Harston's instruction exercisers (zexall and zexdoc), which take much longer.
- `interrupts.txt`: the interrupt, HALT and frame length tests.
- `contention.txt`: the contention and ULA timing tests.
- `floating_bus.txt`: the floating bus tests.
- `snow.txt`: the snow tests.
- `ink_width.txt`: the narrower ink pixels.
- `memory_paging.txt`: the +2A and +3 memory paging tests.
- `keyboard.txt`: the keyboard testers. They have no verdict: their screens show the keys that the list presses.
- `sound.txt`: the AY and sound tests.
- `tape.txt`: the tape tests.
- `disk_saving.txt`: an empty disk of each interface, written by the Spectrum, saved to a file and read again. Run it as `disk.txt`.
- `tape_saving.txt`: `SAVE` of a program, bytes and the screen on every model, instantly and at the real speed, loaded again, and
  BREAK. Its paths are relative to `src/resources`, as the ones of `quick.txt`.
- `snapshot.txt`: the snapshot tests.
- `disk.txt`: demos and games on disk, and a save, a list and a format on the Beta disk and the +3. Its paths are relative to the
  same folder as the ones of `benchmark.txt`. To check a change, run the whole list with both builds and compare the screens and the
  `Disk:` lines: the drives keep their position from one test to the next, so a checksum depends on the tests before it.
- `rewind.txt`: going back in games, and in tapes and disks that are loading. Run it as `disk.txt`.
- `rzx.txt`: RZX recordings of other emulators, played to their end, and recordings made by the runner, replayed and compared. Its
  paths are relative to the same folder as the ones of `benchmark.txt`.
- `benchmark.txt`: games and demos to compare the speed (fps) of two builds. Its paths are relative to the folder that holds
  `BadZX_Deploy` (its `benchmark` and `games` folders), not to the tests folder.

The lists use the file names of the TOSEC "ZX Spectrum - Tests" collection. The tests that only come as `.tar.xz` need
the archive extracted into an `extracted` folder inside the tests folder.
