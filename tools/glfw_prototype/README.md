# GLFW prototype

A small program to try the window code with GLFW before using it in BadZX (it isn't part of the emulator, and only builds on
Windows for now): ways of showing the frames, a second window with its own OpenGL context, and full screen.

```
cmake --build build/x64-release --target glfw_prototype
build\x64-release\glfw_prototype.exe
```

It draws 50 frames per second with bars that move at a constant speed: any irregularity is easy to see. The orange square follows the mouse, and
its distance to the pointer shows the delay.

| Key | Action |
|---|---|
| 1 | Single buffer and `glFlush`, as BadZX does now |
| 2 | Swap the buffers when the frame is ready |
| 3 | Swap them in step with the monitor (vsync), which then sets the speed |
| 4 | The same, waiting until the driver has no frames queued (less delay) |
| B | Borderless window that fills the monitor, as the full screen of BadZX now |
| F | Full screen of GLFW |
| U | Second window, as the detached UI |
| M | Next monitor |
| ESC | Leave the full screen, or exit |

`--monitor n` starts on another monitor.

`--measure` tries every combination for 5 seconds each (about a minute, on the visible desktop). Each frame has its number drawn in two
marks, and the program reads them back from the desktop (only the marks) to know which frames reached the monitor and when:

- **shown/s** and **lost**: the frames that reached the monitor, and the ones that never did.
- **for 20 ms**: the frames that stayed the right time (within 2 ms), and the shortest and longest time of a frame.
- **latency**: from starting to draw a frame until Windows shows it.
- **incomplete**: updates of the monitor with a frame that was still being drawn.
