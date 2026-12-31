#ifndef KEY_MATRIX_H
#define KEY_MATRIX_H

#include <stdint.h>

#define KEY_MATRIX_ROWS 8

// The keys that the Spectrum also sees when others are pressed. Each row has its pressed keys in bits 0 to 4
void Key_matrix_add_ghosts(uint8_t rows[KEY_MATRIX_ROWS]);

#endif
