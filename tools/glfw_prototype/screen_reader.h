#ifndef SCREEN_READER_H
#define SCREEN_READER_H

#include <stdint.h>
#include <stdbool.h>

// Reads from the desktop which frames of the prototype reached the monitor, and when (DXGI desktop duplication, only on Windows).
// Only the pixels of the two marks that the prototype draws in its window are read

#define SCREEN_READER_FRAMES_MAX 4096

// A mark: a magenta cell, the 16 bits of the frame number (white is 1) and another magenta cell
#define MARK_CELL_SIZE 8
#define MARK_BIT_COUNT 16
#define MARK_CELLS     (MARK_BIT_COUNT + 2)
#define MARK_WIDTH     (MARK_CELLS * MARK_CELL_SIZE)

typedef struct
{
    int64_t tick;   // When Windows showed it, in ticks of platform.h
    uint16_t frame;
} Screen_reader_Frame;

typedef struct
{
    Screen_reader_Frame frames[SCREEN_READER_FRAMES_MAX]; // Only the changes of frame
    int frame_count;
    int updates;    // Updates of the monitor
    int incomplete; // Updates with a frame that was still being drawn
    int restarts;   // Times that Windows closed the reading, because the way of showing the windows changed
    char error[128];
} Screen_reader_Result;

// Reads the monitor for some time, in the calling thread. The marks are at (x, top) and (x, bottom), in pixels of the desktop
bool Screen_reader_run(int x, int top, int bottom, int milliseconds, Screen_reader_Result* result);

// The rate at which Windows composes the desktop, 0 if it's unknown
double Screen_reader_get_composition_rate(void);

#endif
