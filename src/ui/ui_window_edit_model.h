#ifndef UI_WINDOW_EDIT_MODEL_H
#define UI_WINDOW_EDIT_MODEL_H

#include "ui_window.h"
#include "models.h"

extern UI_Window UI_window_edit_model;

// Edits a custom model of the settings by its index, or a new one with SETTINGS_NO_CUSTOM_MODEL, which starts as a copy of new_base_id.
// on_saved receives the index of the model. The machine isn't changed, even if it's running that model.
void UI_window_edit_model_open(int custom_model, Model_Id new_base_id, void(*on_saved)(int custom_model));

#endif
