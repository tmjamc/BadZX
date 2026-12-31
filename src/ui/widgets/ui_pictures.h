#ifndef UI_PICTURES_H
#define UI_PICTURES_H

#include <stdint.h>
#include <stdbool.h>

// The pictures of a strip (the timeline of a recording and the rewind), from the screen memory: without border, multicolour nor ULAplus

#define UI_PICTURE_WIDTH       96.0f
#define UI_PICTURE_HEIGHT      72.0f
#define UI_PICTURE_GAP         4.0f
#define UI_PICTURE_BORDER      2.0f
#define UI_PICTURE_TIME_HEIGHT 20.0f

#define UI_PICTURES_COUNT      32 // More than the ones of the widest strip

typedef struct
{
    unsigned int id;
    bool used;
    int version;
    uint32_t key;
    uint32_t last_render;
} UI_PictureTexture;

// The textures of a strip. All zeros at the start
typedef struct
{
    UI_PictureTexture textures[UI_PICTURES_COUNT];
    uint32_t render_count;
} UI_Pictures;

// The key and the version tell whether the picture is the one that a texture already has. The offset is from the cursor: it's marked at 0, and
// what is after it is dimmed. The screen can be NULL if there is no picture
void UI_picture_render(UI_Pictures* pictures, uint32_t key, int version, const uint8_t* screen, int offset, const char* time, float x, float y);
void UI_picture_render_empty(float x, float y);
void UI_pictures_clean_up(UI_Pictures* pictures);

#endif
