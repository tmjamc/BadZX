// Atlas builder: puts the pictures of src/resources/images/atlas together in texture.png and writes their coordinates in texture_atlas.h.
// See README.md in this folder.

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include "miniz.h"
#include "stb_image.h"

#define ATLAS_WIDTH     1024
#define ATLAS_HEIGHT    1024
#define PICTURE_GAP     1    // Transparent pixels between two pictures
#define PICTURES_MAX    512
#define NAME_LENGTH_MAX 64
#define BYTES_PER_PIXEL 4
#define PNG_LEVEL       10   // The best compression of miniz

typedef struct
{
    char name[NAME_LENGTH_MAX]; // In upper case, as in the header
    bool is_icon;
    uint8_t* pixels;
    int width;
    int height;
    int x;
    int y;
} Picture;

typedef struct
{
    int y;
    int height;
    int used_width;
} Row;

static Picture pictures[PICTURES_MAX];
static int picture_count = 0;
static Row rows[PICTURES_MAX];
static int row_count = 0;
static uint8_t atlas[ATLAS_WIDTH * ATLAS_HEIGHT * BYTES_PER_PIXEL];

// The name of a picture is its file name without ".png", in upper case. It must be valid in a #define
static bool set_picture_name(Picture* picture, const char* file_name)
{
    const size_t length = strlen(file_name) - strlen(".png");
    if (length == 0 || length >= NAME_LENGTH_MAX)
    {
        return false;
    }

    for (size_t i = 0; i < length; i++)
    {
        const char c = file_name[i];
        if (c >= 'a' && c <= 'z')
        {
            picture->name[i] = (char)(c - 'a' + 'A');
        }
        else if ((c >= '0' && c <= '9') || c == '_')
        {
            picture->name[i] = c;
        }
        else
        {
            return false;
        }
    }

    picture->name[length] = '\0';
    return true;
}

static bool load_folder(const char* folder, bool is_icon)
{
    char path[MAX_PATH];
    snprintf(path, sizeof(path), "%s\\*.png", folder);

    WIN32_FIND_DATAA found;
    const HANDLE find = FindFirstFileA(path, &found);
    if (find == INVALID_HANDLE_VALUE)
    {
        printf("There are no .png files in %s\n", folder);
        return false;
    }

    bool result = true;
    do
    {
        if (picture_count == PICTURES_MAX)
        {
            printf("Too many pictures, the maximum is %d\n", PICTURES_MAX);
            result = false;
            break;
        }

        Picture* picture = &pictures[picture_count];
        picture->is_icon = is_icon;
        if (!set_picture_name(picture, found.cFileName))
        {
            printf("%s: the name can only have lowercase letters, digits and _\n", found.cFileName);
            result = false;
            break;
        }

        snprintf(path, sizeof(path), "%s\\%s", folder, found.cFileName);
        int channels;
        picture->pixels = stbi_load(path, &picture->width, &picture->height, &channels, BYTES_PER_PIXEL);
        if (picture->pixels == NULL)
        {
            printf("%s can't be read: %s\n", path, stbi_failure_reason());
            result = false;
            break;
        }

        picture_count++;
    }
    while (FindNextFileA(find, &found));

    FindClose(find);
    return result;
}

// The tallest first, so the rows waste little space, then by name, so the result doesn't depend on the order of the files
static int compare_heights(const void* a, const void* b)
{
    const Picture* picture_a = a;
    const Picture* picture_b = b;

    if (picture_a->height != picture_b->height)
    {
        return picture_b->height - picture_a->height;
    }

    const int names = strcmp(picture_a->name, picture_b->name);
    return names != 0 ? names : picture_a->is_icon - picture_b->is_icon;
}

static int compare_names(const void* a, const void* b)
{
    const Picture* picture_a = a;
    const Picture* picture_b = b;

    return picture_a->is_icon != picture_b->is_icon ? picture_a->is_icon - picture_b->is_icon : strcmp(picture_a->name, picture_b->name);
}

// Puts each picture in the first row with room for it, or in a new one
static bool place_pictures(void)
{
    qsort(pictures, picture_count, sizeof(Picture), compare_heights);

    int next_row_y = 0;
    for (int i = 0; i < picture_count; i++)
    {
        Picture* picture = &pictures[i];

        int row = 0;
        while (row < row_count && rows[row].used_width + picture->width > ATLAS_WIDTH)
        {
            row++;
        }

        if (row == row_count)
        {
            if (picture->width > ATLAS_WIDTH || next_row_y + picture->height > ATLAS_HEIGHT)
            {
                printf("%s doesn't fit in the atlas (%d x %d)\n", picture->name, ATLAS_WIDTH, ATLAS_HEIGHT);
                return false;
            }

            rows[row_count++] = (Row){ next_row_y, picture->height, 0 };
            next_row_y += picture->height + PICTURE_GAP;
        }

        picture->x = rows[row].used_width;
        picture->y = rows[row].y;
        rows[row].used_width += picture->width + PICTURE_GAP;
    }

    return true;
}

static void draw_pictures(void)
{
    for (int i = 0; i < picture_count; i++)
    {
        const Picture* picture = &pictures[i];
        const size_t line_size = (size_t)picture->width * BYTES_PER_PIXEL;

        for (int y = 0; y < picture->height; y++)
        {
            memcpy(&atlas[((picture->y + y) * ATLAS_WIDTH + picture->x) * BYTES_PER_PIXEL], &picture->pixels[y * line_size], line_size);
        }
    }
}

static bool write_file(const char* file_name, const void* buffer, size_t length)
{
    FILE* file = fopen(file_name, "wb");
    if (file == NULL)
    {
        printf("%s can't be written\n", file_name);
        return false;
    }

    const bool written = fwrite(buffer, 1, length, file) == length;
    const bool closed = fclose(file) == 0;
    if (!written || !closed)
    {
        printf("%s can't be written\n", file_name);
        return false;
    }

    return true;
}

static bool write_texture(const char* file_name)
{
    size_t length;
    void* png = tdefl_write_image_to_png_file_in_memory_ex(atlas, ATLAS_WIDTH, ATLAS_HEIGHT, BYTES_PER_PIXEL, &length, PNG_LEVEL, MZ_FALSE);
    if (png == NULL)
    {
        printf("Not enough memory\n");
        return false;
    }

    const bool result = write_file(file_name, png, length);
    mz_free(png);
    return result;
}

static bool write_header(const char* file_name)
{
    static char text[PICTURES_MAX * 512];
    const size_t size = sizeof(text);

    qsort(pictures, picture_count, sizeof(Picture), compare_names);

    int length = snprintf(text, size,
        "// Made by tools/atlas_builder from the pictures of images/atlas: don't edit it by hand\r\n"
        "\r\n"
        "#ifndef TEXTURE_ATLAS_H\r\n"
        "#define TEXTURE_ATLAS_H\r\n"
        "\r\n");

    for (int i = 0; i < picture_count && !pictures[i].is_icon; i++)
    {
        const Picture* picture = &pictures[i];
        length += snprintf(text + length, size - length,
            "#define ATLAS_%s_X %d\r\n"
            "#define ATLAS_%s_Y %d\r\n"
            "#define ATLAS_%s_WIDTH %d\r\n"
            "#define ATLAS_%s_HEIGHT %d\r\n"
            "\r\n",
            picture->name, picture->x, picture->name, picture->y, picture->name, picture->width, picture->name, picture->height);
    }

    length += snprintf(text + length, size - length, "// x, y, width, height\r\n");
    for (int i = 0; i < picture_count; i++)
    {
        const Picture* picture = &pictures[i];
        if (picture->is_icon)
        {
            length += snprintf(text + length, size - length, "#define ATLAS_ICON_%-22s %d, %d, %d, %d\r\n",
                picture->name, picture->x, picture->y, picture->width, picture->height);
        }
    }

    length += snprintf(text + length, size - length, "\r\n#endif\r\n");

    return write_file(file_name, text, (size_t)length);
}

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        printf("Usage: atlas_builder <resources folder>\n");
        return 1;
    }

    char pictures_folder[MAX_PATH];
    char icons_folder[MAX_PATH];
    char texture_name[MAX_PATH];
    char header_name[MAX_PATH];
    snprintf(pictures_folder, MAX_PATH, "%s\\images\\atlas", argv[1]);
    snprintf(icons_folder, MAX_PATH, "%s\\images\\atlas\\icons", argv[1]);
    snprintf(texture_name, MAX_PATH, "%s\\images\\texture.png", argv[1]);
    snprintf(header_name, MAX_PATH, "%s\\texture_atlas.h", argv[1]);

    if (!load_folder(pictures_folder, false) || !load_folder(icons_folder, true) || !place_pictures())
    {
        return 1;
    }

    draw_pictures();

    if (!write_texture(texture_name) || !write_header(header_name))
    {
        return 1;
    }

    const Row* last_row = &rows[row_count - 1];
    printf("%d pictures in texture.png, %d of its %d lines used\n", picture_count, last_row->y + last_row->height, ATLAS_HEIGHT);
    return 0;
}
