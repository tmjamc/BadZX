#ifndef UI_SETTINGS_DISPLAY_H
#define UI_SETTINGS_DISPLAY_H

#include <stdbool.h>
#include "ui_window_settings.h"
#include "display.h"

extern UI_SettingsPage UI_settings_display;

const char* UI_settings_display_get_shader_name(Display_ShaderId shader_id);
bool UI_settings_display_is_sharp(void); // The filter chosen in the page, maybe not applied yet, is the one of the sharp pixels

#endif
