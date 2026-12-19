# BadZX

BadZX is a ZX Spectrum emulator with a particular interest in the machine's quirks: precise CPU/ULA timing, unusual video effects, analogue display artefacts, and the hardware behaviour that made the original machines interesting.

The goal is to combine accurate emulation with a modern, practical interface—without losing the imperfections that are part of the Spectrum experience.

*BadZX — Emulates the bad to make it good.*

## Current features

The following features are implemented in the current version.

### Emulated machines

- Sinclair ZX Spectrum 48K
- Sinclair ZX Spectrum 128K
- Sinclair ZX Spectrum +2
- Sinclair ZX Spectrum +2A
- Sinclair ZX Spectrum +3
- Pentagon 128K

### Emulation accuracy

- **Cycle-by-cycle Z80 and ULA emulation.** CPU and video timing are modelled at the T-state level to reproduce timing-sensitive effects used by games and demos.
- **ULA contention and timing-sensitive video effects**, including multicolour effects and raster effects such as border bars.
- **Floating-bus behaviour.**
- **ULA snow effect**, on machine/ULA combinations where the original hardware exhibits it.
- **Analogue video-interference simulation.** BadZX can model noise associated with the +12 V supply rail feeding the lower RAM, producing image artefacts such as banding/jailbars and diagonal patterns.

### Video and display

- Display shaders that reproduce several ways of connecting a Spectrum to a television, including:
  - RF
  - Composite
  - S-Video
  - RGB
- A crisp scaling shader designed to avoid uneven pixel sizes when scaling by non-integer factors.
- **GigaScreen anti-flicker.** Optional blending of alternating frames, with two selectable blending strengths.
- **ULAplus support**, including its 64-colour palette extension.
- Refresh-rate-aware presentation targeting 50 Hz and 100 Hz displays, helping scrolling games and demos avoid repeated or dropped frames when the display refresh rate is suitable.

### Audio

- Low-latency audio output using **WASAPI**.

### User interface

- A custom, full OpenGL interface, written from scratch without an external GUI toolkit.
- Detachable interface window. The emulation display and controls can be placed on separate monitors.
- The interface is designed around ease of use while keeping emulation controls accessible.

### Files currently supported

| Type | Supported formats |
| --- | --- |
| Tape images | `.tap`, `.tzx` |
| Snapshots | `.z80` |
| Disk images | `.trd`, `.scl`, `.dsk` |

### Controllers

- Game-controller support through **HIDAPI** and **XInput**.
- Tested/targeted controller families include Xbox controllers, Nintendo Switch Pro Controllers, Sony DualShock 4 and DualSense controllers, Zero Delay arcade encoders, and generic gamepads.
- Up to two controllers can be used simultaneously.
- Each controller can emulate one of the following joystick interfaces:
  - Kempston
  - Sinclair
  - Cursor
  - Fuller

### Implementation and libraries

BadZX is written in standard C, using a deliberately straightforward, old-school approach.

Third-party libraries currently used:

- [cJSON](https://github.com/davegamble/cjson)
- [glad](https://github.com/dav1dde/glad)
- [HIDAPI](https://github.com/libusb/hidapi)
- [miniaudio](https://github.com/mackron/miniaudio)
- [stb](https://github.com/nothings/stb)

## References

The following projects and references were consulted for ideas and compatibility research; BadZX does not claim to implement their full feature sets.

- [ESPectrum](https://github.com/EremusOne/ESPectrum) - WD1793 emulation.

- [Unreal Speccy Portable](https://github.com/djdron/unrealspeccyp) - Pentagon 128k timings and demos testing.
- [Fuse](https://fuse-emulator.sourceforge.net/) — Z80, AY-3-8912 and µPD765A emulation, Instant tape load.

- [Spectramine](https://fuse-emulator.sourceforge.net/) — Snow effect comparison tests.

- [Spectrum Computing Forums](https://spectrumcomputing.co.uk/forums/)

## The philosophy behind BadZX

The ZX Spectrum was a product of engineering compromises.

Designed to make home computing affordable, it achieved its price through clever hardware integration, shared resources and some rather unusual architectural decisions. There was no dedicated sprite hardware, no hardware scrolling, very limited colour resolution, a simple one-bit sound output and a video system that competed with the CPU for memory access.

But these limitations had an unexpected consequence: they helped create an extraordinary generation of programmers.

To write sophisticated software for the Spectrum, developers had to understand the machine at a very low level. They learned to count processor cycles, manage every byte of memory, manipulate individual bits, optimize assembly routines, synchronize graphics with the video signal and find creative solutions to problems that other computers solved in hardware.

The Spectrum didn't always make programming easy. It made programmers think.

Many of the techniques developed to overcome its limitations became remarkable demonstrations of ingenuity, some of which still impress programmers decades later.

**BadZX embraces this philosophy.**

Its purpose is not to improve the original hardware, hide its imperfections or make it behave like a modern computer. It is to reproduce the machine as faithfully as possible, including the quirks, limitations and unexpected behaviours that made it so interesting.

Because sometimes, the limitations are what make a machine special.

*BadZX is a work in progress. There are a lot of features, functionalities and optional ideas planned to implement.*
