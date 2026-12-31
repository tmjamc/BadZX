#include "key_matrix.h"

#include <stdbool.h>
#include "settings.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// The diodes of the keyboard are in the wires of the rows, not in the keys, so a pressed key joins the wires of its row and its column. Two rows
// with a key pressed in the same column are joined, and each one reads the keys of both: three keys in the corners of a rectangle also give the fourth
void Key_matrix_add_ghosts(uint8_t rows[KEY_MATRIX_ROWS])
{
    if (!Settings_current.quirks.ghost_keys)
    {
        return;
    }

    // A row that gets new keys can be joined to others by them
    bool changed = true;
    while (changed)
    {
        changed = false;
        for (int i = 0; i < KEY_MATRIX_ROWS; i++)
        {
            for (int j = i + 1; j < KEY_MATRIX_ROWS; j++)
            {
                if ((rows[i] & rows[j]) != 0 && rows[i] != rows[j])
                {
                    rows[i] |= rows[j];
                    rows[j] = rows[i];
                    changed = true;
                }
            }
        }
    }
}
