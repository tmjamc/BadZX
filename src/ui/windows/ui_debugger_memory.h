#ifndef UI_DEBUGGER_MEMORY_H
#define UI_DEBUGGER_MEMORY_H

#include <stdint.h>
#include <stdbool.h>
#include "ui_window.h"

// The memory in the window of the debugger: as the CPU sees it, or one page

#define UI_DEBUGGER_MEMORY_ROWS   8
#define UI_DEBUGGER_MEMORY_HEIGHT (28.0f + 4.0f + UI_DEBUGGER_MEMORY_ROWS * 18.0f)

void UI_debugger_memory_render(const UI_Window* window, float x, float y, float width);
void UI_debugger_memory_close(void);
void UI_debugger_memory_show(uint16_t address); // As the CPU sees it
void UI_debugger_memory_show_ram(int page, uint16_t offset, uint16_t address); // The page, or without paging its address

// The registers and the memory only change while it's stopped, and never in a recording, as it would be another game from there on
bool UI_debugger_can_edit(void);

#endif
