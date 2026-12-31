#ifndef GAME_NAMES_H
#define GAME_NAMES_H

#include <stddef.h>

// Tells which game a file can be from its name

#define GAME_NAMES_SIZE 256 // Bytes, with the final zero

typedef enum
{
    GAME_NAMES_DIFFERENT,
    GAME_NAMES_SIMILAR, // One has all the words of the other one: Renegade 2 - Target Renegade, and Target: Renegade
    GAME_NAMES_SAME     // But for the articles, the capital letters, the accents, the spaces, the punctuation and the Roman numbers
} Game_NamesLikeness;

// Takes the title out of the name of a file, without what isn't part of it: "Exolon - Side A - 128k (1987)(Hewson).tzx" is Exolon, and
// "SabreWulf.tap" is Sabre Wulf. The result can be empty
void Game_names_get_title(const char* file_name, char title[GAME_NAMES_SIZE]);

Game_NamesLikeness Game_names_compare(const char* title, const char* other_title);

#endif
