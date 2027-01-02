# BadZX

BadZX is a ZX Spectrum emulator with a particular interest in the machine's quirks: precise CPU/ULA timing, unusual video effects, analogue display artefacts, and the hardware behaviour that made the original machines interesting.

The goal is to combine accurate emulation with a modern, practical interface—without losing the imperfections that are part of the Spectrum experience.

*BadZX — Emulates the bad to make it good.*

> **Platforms:** BadZX runs on **Windows 10 and 11**, **Linux** and **macOS**. The Linux and macOS versions are **experimental**: the macOS one works well on the two real Macs it has been tried on so far, a MacBook Air M1 and a MacBook Pro 14" M1. [More reports](https://github.com/tmjamc/BadZX/issues/3), especially from other Macs, are very welcome.
>
> | System | Needs |
> | --- | --- |
> | Windows | Windows 10 or 11, x64, a CPU with AVX2 |
> | Linux | x64, a CPU with AVX2, glibc 2.35 or newer (Ubuntu 22.04, Debian 12...), X11 or a Wayland session with XWayland |
> | macOS | macOS 11 or later, an Apple chip (M1 or newer) |
>
> There is nothing to install. On macOS, BadZX has to be allowed the first time, because it isn't signed with a paid Apple account: the [user manual](#user-manual) in the download explains how.

## User manual

Each release from v0.4.0-alpha includes a manual. Press **F1** in the emulator, or choose **Help** in the context menu, to open it in your browser. It covers loading games, the models, saving, the keyboard shortcuts, the managers, SD cards, the ZX Printer, RZX recordings, the debugger, joysticks and the mouse, and the display settings, with a section for when something doesn't work.

In the repository it's [docs/manual.html](docs/manual.html). GitHub shows the source of that file, not the page, so open it from a copy of the repository.

## Current features

The following features are implemented in the current version.

### Emulated machines

- Sinclair ZX Spectrum 16K
- Sinclair ZX Spectrum 48K
- Sinclair ZX Spectrum 128K
- Sinclair ZX Spectrum +2
- Sinclair ZX Spectrum +2A
- Sinclair ZX Spectrum +3
- Inves Spectrum+
- Pentagon 128K
- Scorpion ZS-256
- Custom models based on any of these, with other ROMs, and with or without the AY and the Beta Disk
- **DivMMC**, with the image of an SD card, to read and write, or a folder of the computer, read only. It needs the ROM of esxDOS, which isn't included.
- **ZX Printer**, with its paper in a window, which can be saved as a picture.

### Emulation accuracy

- **Cycle-by-cycle Z80 and ULA emulation.** CPU and video timing are modelled at the T-state level to reproduce timing-sensitive effects used by games and demos.
- **ULA contention and timing-sensitive video effects**, including multicolour effects and raster effects such as border bars.
- **Floating-bus behaviour.**
- **ULA snow effect**, on machine/ULA combinations where the original hardware exhibits it.
- **Flash bug of the ULA** (16K, 48K, 128K, +2): the flash signal is not in sync with the pixels, so the last pixel of a cell follows the flash of the next cell where its pixel changes between the two cells (the flashing cursor isn't affected).
- **Narrower ink pixels** (16K, 48K, 128K, +2): the ULA selects the paper 8 ns later than the ink, so dark ink on a bright paper is a little narrower, as the Bright Miner test shows.
- **Inves Spectrum+ quirks**: its RAM ANDed with the data written to port 0xFE, EAR xor MIC, RAM corruption during the interrupt acknowledge, and its border snow.
- **Scorpion ZS-256**: the wait of its instructions for an even T-state, its border in steps of 8 pixels, and its service monitor, which opens with the Magic button.
- **Ghost keys** of the keyboard: three keys in the corners of a rectangle of the matrix also give the fourth one.
- The floating bus, the snow, the flash bug, the narrower ink pixels, the border snow of the Inves and the ghost keys can be turned off in the settings.
- **Analogue video-interference simulation**, each effect with its own level (0 to 10) in the Quirks page of the settings:
  - **Jailbars**: faint vertical lines over the screen area, from the noise of the ULA's regular memory reads.
  - **Bus noise** (16K, 48K): faint lines at the moments the CPU accesses the memory, diagonal in the border. They follow the real timing of the running code, so they change with what the program does.
  - **Power ripple**: thin diagonal lines and broad bands that roll slowly, from a noisy power supply.

### Video and display

- Display shaders that reproduce several ways of connecting a Spectrum to a television, including:
  - RF (the default)
  - Composite
  - S-Video
  - RGB
- **False colours of PAL** in the RF and composite shaders: fine patterns of pixels get colours, which programs such as *Chromatrons Attack* use to draw.
- A crisp scaling shader designed to avoid uneven pixel sizes when scaling by non-integer factors.
- **GigaScreen anti-flicker.** Optional blending of alternating frames, with two selectable blending strengths.
- **ULAplus support**, including its 64-colour palette extension. It can be turned off in the display settings.
- Refresh-rate-aware presentation targeting 50 Hz and 100 Hz displays, helping scrolling games and demos avoid repeated or dropped frames when the display refresh rate is suitable. In full screen at one of those rates, the emulation follows the monitor, without tearing.

### Audio

- Low-latency audio output using **WASAPI** on Windows, **PulseAudio** (also PipeWire) or **ALSA** on Linux, and **Core Audio** on macOS.
- **Sound manager** with separate volumes for the beeper, AY-3-8912, DAC, tape and disk drive, and a live view of the beeper, AY channel and DAC waves.
- **Covox** and **SpecDrum**, the interfaces that play samples, on any model.
- **TurboSound**, a second AY chip.
- AY stereo modes: ACB, ABC and mono.
- Optional **TV speaker** filter, which makes the sound closer to that of a TV.
- **Floppy drive sounds** for the Beta Disk and the +3: motor, head steps and seeks.

### User interface

- A custom, full OpenGL interface, written from scratch without an external GUI toolkit.
- Detachable interface window. The emulation display and controls can be placed on separate monitors.
- The interface is designed around ease of use while keeping emulation controls accessible.
- **UI scale** for high-resolution monitors: it follows the scale of the system, or a fixed one from 100 to 200 %.
- Information about the selected game in the open dialog (title, publisher, year, authors, machine and screens), looked for online in [ZXInfo](https://zxinfo.dk) if you allow it, and a model proposed for it. On Linux it needs `libcurl`, which most systems already have.
- Keyboard control of dialogs: RETURN and ESC, list navigation with the cursor keys, and finding files by typing in the open dialog.
- **Symbols and commands window** (Tab): finds a symbol or a BASIC command by its name, shows its Spectrum keys and types it.
- **On-screen keyboard** with the Spectrum's keys, which can be clicked with the mouse; CAPS SHIFT and SYMBOL SHIFT stay pressed until they are clicked again, and clicking one while the other is pressed enters the extended mode.

### Files currently supported

| Type | Supported formats |
| --- | --- |
| Tape images | `.tap` and `.tzx` (load and save), `.pzx`, `.csw`, `.wav` |
| Snapshots | `.z80` and `.sna` (load and save), `.szx`, `.sp` and `.sem` (load) |
| Disk images | `.trd` and `.dsk` (load and save), `.scl` |
| Input recordings | `.rzx` (play and record) |
| Pokes | `.pok` (load, and save from the memory search) |
| Archives | `.zip` (opened like a folder), `.gz` (e.g. `game.tap.gz`) |

Snapshots are saved as `.sna` when the file name ends with `.sna`, otherwise as `.z80`, which keeps more of the state (both interrupt flip-flops, the +2A/+3 paging and the position in the frame). The Scorpion can only be saved as `.z80`.

Tapes and disks can be loaded automatically when they're opened (auto-load). Tapes can load at normal speed, Fast (the emulator runs at full speed, muted if you like) or Fastest (also with the blocks read by the ROM loaded at once). The tape manager shows the archive info of TZX and PZX files (title, publisher, authors...).

What a program saves with the routine of the ROM (`SAVE`) goes to the inserted tape (`.tap` or `.tzx`), at its end or replacing its contents, or to a new `.tap` file. With the Fastest speed it's saved at once.

### Rewind

- Hold **F6** to go back in the last minute of the game, with a strip of pictures to choose the moment, and go on from there. No recording is needed. Tapes that are loading go back too. While an RZX is recorded or played, it pauses and opens the RZX Recording manager.

### Debugger

- **Stop at any instruction** (F12), step into, over and out, run to a line, and **step back**, which undoes the last steps with the memory and the picture as they were.
- **Breakpoints** on an address, on reading or writing the memory, on a port, on the interrupt or at a T-state of the frame.
- The code, with the **names of the routines** of the original ROMs, the registers, the stack and the memory, by address or by page. The memory and the registers can be changed.
- The T-states of each step, with the **contended** ones apart, and the **point of the screen** that the ULA is drawing.
- **Memory search**: finds where a game keeps its lives or its energy while you play, to change it, freeze it or save it as a `.pok` file.

### RZX recordings

- **Play** `.rzx` recordings, including the ones made by other emulators if they contain their snapshot.
- **Record** what you play, on every model except the Inves Spectrum+ and the custom ones.
- **Bookmarks.** Points of a recording that are easy to go back to. They're inserted by hand while recording.
- **Finish.** Saves a small copy of a recording, without bookmarks, to share it.
- **Timeline.** Go to any moment of a recording, back or forward, with a strip of pictures and a bar, or frame by frame, and record again from there. The last change can be undone.
- **Take over.** While a recording plays, go on recording from that point in a new file.
- All of it is in the **RZX Recording manager**, a window that also shows the progress and the details of the recording.

### Controllers

- Game-controller support through **HIDAPI** and **XInput** on Windows, and **GLFW** on Linux and macOS.
- Tested/targeted controller families include Xbox controllers, Nintendo Switch Pro Controllers, Sony DualShock 4 and DualSense controllers, Zero Delay arcade encoders, and generic gamepads.
- Up to two controllers can be used simultaneously.
- A controller is assigned to joystick 1 as Kempston automatically when no joystick is configured.
- Each controller can emulate one of the following joystick interfaces:
  - Kempston
  - Sinclair
  - Cursor
  - Fuller
- **Kempston mouse**, with its three buttons and its wheel. A click on the screen captures the PC mouse, and Esc releases it.

### Implementation and libraries

BadZX is written in standard C, using a deliberately straightforward, old-school approach.

Third-party libraries currently used:

- [cJSON](https://github.com/davegamble/cjson)
- [glad](https://github.com/dav1dde/glad)
- [GLFW](https://github.com/glfw/glfw)
- [HIDAPI](https://github.com/libusb/hidapi) (only on Windows)
- [miniaudio](https://github.com/mackron/miniaudio)
- [miniz](https://github.com/richgel999/miniz)
- [SQLite](https://www.sqlite.org)
- [stb](https://github.com/nothings/stb)

Most of the UI icons are from [Fluent UI System Icons](https://github.com/microsoft/fluentui-system-icons) (MIT License).
The picture of the on-screen keyboard was drawn for BadZX from photos of the real one, with the letters of [TeX Gyre Heros](https://www.gust.org.pl/projects/e-foundry/tex-gyre/heros) (GUST Font License).

The UI font is [Selawik](https://github.com/microsoft/Selawik) (SIL Open Font License 1.1), drawn into the texture atlases. The fixed width one is [Cascadia Mono](https://github.com/microsoft/cascadia-code) (SIL Open Font License 1.1).

The information and the screens of the games come from [ZXDB](https://github.com/zxdb/ZXDB) (Open Database License 1.0), a database of Spectrum software, through the API of [ZXInfo](https://zxinfo.dk). BadZX doesn't include any of that data: it asks for it, only if the user allows it, and keeps it in their computer.

## What's next

This is the plan until the first beta. The order and the contents can change, and there are no dates.

| Version | Planned |
| --- | --- |
| 0.12.0 | Opening files by dropping them on the window or with "Open with", autofire, `.csw` tapes, the late timings of some 48K, 128K and +2 machines, and run-ahead, to reduce the input lag |
| 0.13.0 | Slow motion, a CPU at 7 and 14 MHz, recording the sound and the video, breakpoints with conditions and symbol files in the debugger, and options for each display shader |
| 0.14.0 | Timex TC2048 and TC2068, with their high resolution modes |
| 0.15.0 | Pentagon 512 and 1024, and `.fdi`, `.udi` and `.td0` disks (load) |
| 0.16.0 | Interface 1 with Microdrives, and `.mdr` cartridges (load and save) |
| 1.0.0-beta | No new features: only fixes and tests |

Ideas, and reports of what doesn't work, are welcome in the [issues](https://github.com/tmjamc/BadZX/issues).

## References

The following projects and references were consulted for ideas and compatibility research; BadZX does not claim to implement their full feature sets.

- [ESPectrum](https://github.com/EremusOne/ESPectrum) — WD1793 emulation.
- [Unreal Speccy Portable](https://github.com/djdron/unrealspeccyp) — Pentagon 128k timings and demos testing.
- [Fuse](https://fuse-emulator.sourceforge.net/) — Z80, AY-3-8912 and µPD765A emulation, Instant tape load and RZX playback.
- [RZX format specification](https://worldofspectrum.net/RZXformat.html), by Ramsoft — RZX playback and recording.
- [El Inves Spectrum+, a fondo](http://www.zxprojects.com/inves/) — Inves Spectrum+ hardware description and measurements.
- [Spectramine](https://hype.retroscene.org/blog/1089.html) — Snow effect and Scorpion timing comparison tests.
- [MAME](https://github.com/mamedev/mame) — Paging, ports and Magic button of the Scorpion.
- [Russian FAQ of 1997](https://k1.spdns.de/Vintage/Sinclair/86/Clones/Russia/Pentagon%20(%D0%9F%D0%B5%D0%BD%D1%82%D0%B0%D0%B3%D0%BE%D0%BD)/Russian%20FAQ.html), by Vsevolod Potapov — Scorpion hardware description.
- [Clock Signal (CLK)](https://github.com/TomHarte/CLK) — False colours of the PAL signal.
- [World of Spectrum forums](https://worldofspectrum.org/forums/discussion/22690/interlace-demo/p2) — Cause of the narrower ink pixels.
- [Spectrum ROM disassemblies](https://github.com/ZXSpectrumVault/rom-disassemblies), by Dr. Ian Logan, Dr. Frank O'Hara, Geoff Wearmouth, Paul Farrow, Garry Lancaster, Ian Collier, Matthew Wilson, Andrew Owen and others — Names of the ROM routines in the debugger.
- [Spectrum Computing Forums](https://spectrumcomputing.co.uk/forums/)

## License

BadZX is released under the [MIT License](LICENSE). The licenses of the third-party libraries, icons and font are in [THIRD_PARTY_LICENSES.txt](THIRD_PARTY_LICENSES.txt).

The ROM images in `src/resources/roms` are not covered by the MIT License. They belong to their respective copyright owners.

The floppy drive sounds in `src/resources/sounds` come from the [MAME](https://github.com/mamedev/mame/tree/master/samples) samples and are in the public domain (CC0 1.0).

## The philosophy behind BadZX

The ZX Spectrum was born from engineering compromises. Designed to make home computing affordable, it relied on clever hardware integration and shared resources, resulting in some unusual limitations: no hardware sprites or scrolling, a simple one-bit sound output, and a video system that competed with the CPU for memory access.

These limitations helped shape a generation of resourceful programmers, graphics designers and musicians. They learned to deal with 8×8 pixel blocks that shared just two colours, count processor cycles, manage every byte, optimize assembly code and find creative solutions that pushed the hardware beyond its apparent capabilities.

**The Spectrum didn't always make programming easy. It made programmers think.**

BadZX embraces this philosophy. Its goal is to reproduce the machine as faithfully as possible, including the quirks, limitations and unexpected behaviours that made it so interesting.

**Because sometimes, the limitations are what make a machine special.**

## Building from source

BadZX is built with **CMake** and **Ninja**, with the Microsoft Visual C compiler (MSVC) on Windows, GCC or Clang on Linux, and Clang on macOS. The repository includes CMake configure presets for the three systems. The next sections are for Windows; see also [Linux](#linux-experimental) and [macOS](#macos-experimental).

### Requirements

Install the following tools:

- **Windows 10 or Windows 11, x64**, on a CPU with AVX2 (see [CPU requirements](#cpu-requirements)).
- **Visual Studio or Visual Studio Build Tools**, with the **Desktop development with C++** workload. Make sure the MSVC x64/x86 build tools and a Windows SDK are selected. The workload provides the compiler and Windows resource tools used by the project.
- **CMake 3.28 or newer.** This is the minimum version declared by `CMakeLists.txt`.
- **Ninja**, available on `PATH`. The supplied CMake presets use Ninja as their generator.
- **Git**, to clone the repository.

The third-party libraries used by BadZX are included in the repository under `src/libs`, so a separate vcpkg or package-manager installation is not required for the standard build.

### 1. Clone the repository

```powershell
git clone https://github.com/tmjamc/BadZX.git
cd BadZX
```

### 2. Open an MSVC developer terminal

Before configuring the project, open **Developer PowerShell for Visual Studio** or the **x64 Native Tools Command Prompt for Visual Studio**. This initializes the environment so CMake can find `cl.exe` and the Windows SDK tools.

Check that the required tools are available:

```powershell
cmake --version
ninja --version
cl
```

If `cl` or `ninja` is not found, check the Visual Studio workload/components and make sure Ninja and CMake are on `PATH`.

### 3. Configure and build

The repository provides these configure presets:

| Preset | Configuration | Notes |
| --- | --- | --- |
| `x64-debug` | Debug | Debug build for 64-bit Windows. |
| `x64-release` | Release | Optimized release build. |
| `x64-release-pgo-gen` | Release | Instrumented build for collecting profile-guided optimization data. |
| `x64-release-pgo-use` | Release | Uses previously collected profile-guided optimization data. |

For a normal development build, configure and build Debug:

```powershell
cmake --preset x64-debug
cmake --build build/x64-debug --parallel
```

For an optimized Release build:

```powershell
cmake --preset x64-release
cmake --build build/x64-release --parallel
```

The resulting executable is `build\x64-debug\BadZX.exe` or `build\x64-release\BadZX.exe`, depending on the selected preset. The build also copies the manual and its pictures next to it, for the Help command. Run it from PowerShell, for example:

```powershell
.\build\x64-release\BadZX.exe
```

After changing source files, run the corresponding `cmake --build` command again. CMake and Ninja will rebuild the files that need updating.

### Linux (experimental)

It needs GCC or Clang, CMake 3.28 or newer, Ninja and the X11 headers. On Ubuntu 24.04:

```
sudo apt install build-essential cmake ninja-build xorg-dev
cmake --preset linux-release
cmake --build build/linux-release --parallel
./build/linux-release/BadZX
```

It uses X11, also in a Wayland session, and PulseAudio (or PipeWire) or ALSA for the sound. Game controllers are read through GLFW, which knows the layout of the usual ones; with any other, the first stick or the D-pad moves and every button fires.

### macOS (experimental)

It needs a Mac with an Apple chip, the command line tools of Xcode (`xcode-select --install`), CMake 3.28 or newer and Ninja:

```
cmake --preset macos-release
cmake --build build/macos-release --parallel
./build/macos-release/BadZX
```

### Packages of Linux and macOS

`tools/package.sh` makes the files to download: a `.tar.gz` on Linux and a zip with `BadZX.app` on macOS. GitHub also makes them on each push, as artifacts of the [Build](.github/workflows/build.yml) workflow.

```
tools/package.sh build/linux-release package
```

### CPU requirements

On Windows and Linux, BadZX needs a 64-bit CPU with **AVX2** (Intel Core 4th generation "Haswell" or later, AMD Ryzen or later). Every source file is compiled with `/arch:AVX2` except `src/app/entry.c`, which holds `main` and checks the CPU at startup: on a processor without AVX2, BadZX shows an error message and exits instead of crashing. On Linux, `src/app/entry_posix.c` does the same. On the Apple chips it uses plain C code instead of AVX2.

### Optional: profile-guided optimization (PGO)

The supplied `x64-release-pgo-gen` and `x64-release-pgo-use` presets enable MSVC's profile-guided optimization workflow. First create and build the instrumented configuration:

```powershell
cmake --preset x64-release-pgo-gen
cmake --build build/x64-release-pgo-gen --parallel
```

Run the instrumented `BadZX.exe` and exercise representative workloads so that the compiler can collect profile data. It can also run them on its own, without a window, with the hidden `--pgo-train` option and a list of tapes and snapshots (`tools/pgo_training.txt` is an example: its files aren't in the repository):

```powershell
.\build\x64-release-pgo-gen\BadZX.exe --pgo-train tools\pgo_training.txt <folder of the files> | Out-Default
```

It writes the profile data (`BadZX!1.pgc`) next to the executable when it exits: move it to the `pgo` directory. Then configure and build the optimized profile-use configuration:

```powershell
cmake --preset x64-release-pgo-use
cmake --build build/x64-release-pgo-use --parallel
```

The PGO configuration uses the `pgo` directory in the repository by default. The profile-use build depends on profile data having been generated first; it is not a standalone alternative to the normal Release build.

On Linux, `tools/pgo_linux.sh` does everything with GCC 12 or later, with the presets `linux-release-pgo-gen` and `linux-release-pgo-use`. The result is `build/linux-release-pgo-use/BadZX`:

```bash
bash tools/pgo_linux.sh <folder of the files>
```

On macOS, the preset `macos-release-pgo-use` builds BadZX with the profile of the repository, `tools/pgo_macos.profdata`. `tools/pgo_macos.sh` makes that profile on Linux x64, not on a Mac, with Clang and its `llvm-profdata` (the package `llvm` of Ubuntu):

```bash
bash tools/pgo_macos.sh <folder of the files>
```


*BadZX is a work in progress. There are a lot of features, functionalities and optional ideas planned to implement.*
