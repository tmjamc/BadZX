#ifndef MEASURE_H
#define MEASURE_H

#include <stdint.h>
#include <stdbool.h>

// Hidden command-line option: BadZX --measure, or BadZX --measure 10 to close by itself after 10 seconds
#define MEASURE_OPTION "--measure"

// Measures how regularly the audio device asks for the sound and the frames are shown, and prints a report when the application
// ends. Without Measure_start the other functions do nothing. The first one is called before the other threads start and the last
// one after they end. The others can be called from any thread
void Measure_start(int seconds); // 0 to measure until the user closes it
void Measure_end(void);

// A line of the report, with the time. Not added if it's the same as the last one
void Measure_note(const char* format, ...);

// The audio device asks for sound. Direct if it takes the last frame made, otherwise missing is what the queue didn't have
void Measure_sound_request(bool direct, int missing_samples);
void Measure_sound_made(void);

// Just after showing a frame. The ticks are when it started and when it was ready to be shown
void Measure_frame(bool full_screen, bool synchronized, int64_t start_tick, int64_t ready_tick);

// The frames aren't at 50 per second now (fast forward or a tape that loads fast)
void Measure_skip(void);

#endif
