#ifndef UI_GAME_PICTURES_H
#define UI_GAME_PICTURES_H

#include "game_lookup.h"

#define UI_GAME_PICTURE_HEIGHT 100.0f

// The screens of a game in the panel of the open dialog, from the right edge to the left. Returns the width that they take, with their margin,
// or 0 if there are none
float UI_game_pictures_render(const Game_Lookup* lookup, float right_x, float y);
void UI_game_pictures_clean_up(void);

#endif
