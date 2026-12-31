#include "test_list.h"

#include <stdlib.h>
#include <string.h>
#include "compiler.h"
#include "platform.h"
#include "snapshot.h"
#include "tape.h"
#include "tape_player.h"
#include "resources.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define FIELD_COUNT 4

static const Test_ListModel MODEL_NAMES[] =
{
    { "16k", MODEL_ZX_SPECTRUM_16K_ID, IDR_SNAPSHOT_16K_LOAD },
    { "48k", MODEL_ZX_SPECTRUM_48K_ID, IDR_SNAPSHOT_48K_LOAD },
    { "128k", MODEL_ZX_SPECTRUM_128K_ID, IDR_SNAPSHOT_128K_LOAD },
    { "plus2", MODEL_ZX_SPECTRUM_128K_PLUS2_ID, IDR_SNAPSHOT_128K_P2_LOAD },
    { "plus2a", MODEL_ZX_SPECTRUM_128K_PLUS2A_ID, IDR_SNAPSHOT_128K_P2A_LOAD },
    { "plus3", MODEL_ZX_SPECTRUM_128K_PLUS3_ID, IDR_SNAPSHOT_128K_P3_LOAD },
    { "inves", MODEL_INVES_SPECTRUM_PLUS_ID, IDR_SNAPSHOT_INVES_LOAD },
    { "pentagon", MODEL_PENTAGON_128K_ID, IDR_SNAPSHOT_128K_PENTAGON_LOAD },
};

static char* trim(char* text)
{
    while (*text == ' ' || *text == '\t')
    {
        text++;
    }

    char* end = text + strlen(text);
    while (end > text && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n'))
    {
        *--end = '\0';
    }

    return text;
}

static const Test_ListModel* find_model(const char* name)
{
    for (size_t i = 0; i < sizeof(MODEL_NAMES) / sizeof(MODEL_NAMES[0]); i++)
    {
        if (_stricmp(MODEL_NAMES[i].name, name) == 0)
        {
            return &MODEL_NAMES[i];
        }
    }

    return NULL;
}

bool Test_list_open(Test_List* list, const char* file_name, const char* folder)
{
    list->file = Platform_open_file(file_name, "r");
    list->folder = folder;
    list->line_number = 0;

    if (list->file == NULL)
    {
        printf("The list %s could not be opened\n", file_name);
        return false;
    }

    return true;
}

void Test_list_close(Test_List* list)
{
    fclose(list->file);
    list->file = NULL;
}

bool Test_list_read(Test_List* list, Test_ListEntry* entry)
{
    while (fgets(list->line, sizeof(list->line), list->file) != NULL)
    {
        list->line_number++;

        // The UTF-8 BOM of the first line
        const bool has_bom = list->line_number == 1 && strncmp(list->line, "\xef\xbb\xbf", 3) == 0;

        char* text = trim(has_bom ? list->line + 3 : list->line);
        if (*text == '\0' || *text == '#')
        {
            continue;
        }

        char* fields[FIELD_COUNT] = { "", "", "", "" };

        int field_count = 0;
        for (char* field = text; field != NULL && field_count < FIELD_COUNT; field_count++)
        {
            char* separator = strchr(field, '|');
            if (separator != NULL)
            {
                *separator = '\0';
            }

            fields[field_count] = trim(field);
            field = separator != NULL ? separator + 1 : NULL;
        }

        for (char* c = fields[2]; *c != '\0'; c++)
        {
            if (*c == '\\')
            {
                *c = PATHS_SEPARATOR;
            }
        }

        entry->frames = atoi(fields[1]);
        entry->model = field_count >= 3 && entry->frames > 0 ? find_model(fields[0]) : NULL;
        entry->options = fields[3];
        snprintf(entry->path, sizeof(entry->path), "%s" PATHS_SEPARATOR_TEXT "%s", list->folder, fields[2]);
        return true;
    }

    return false;
}

bool Test_list_load_file(const Test_ListModel* model, const char* path)
{
    if (!Paths_has_file_extension(path, "tap") && !Paths_has_file_extension(path, "tzx") && !Paths_has_file_extension(path, "pzx") && !Paths_has_file_extension(path, "wav"))
    {
        return Test_list_load_snapshot(path);
    }

    Tape_LoadResult result;
    Tape_Image* image = Tape_read_file(path, &result);
    if (image == NULL)
    {
        return false;
    }

    Tape_insert(image);

    // The snapshots of the Inves are saved as 48K: the model is set as in the tape manager
    if (!Snapshot_z80_apply_resource(model->tape_resource_id, Model_get_info(model->id)))
    {
        return false;
    }

    Tape_player_play(true);
    return true;
}

bool Test_list_load_snapshot(const char* path)
{
    Snapshot_Z80Result result = SNAPSHOT_Z80_OK;
    Snapshot_Z80* snapshot = Snapshot_read_from_file(path, &result);

    if (snapshot == NULL || result != SNAPSHOT_Z80_OK)
    {
        Snapshot_z80_free(snapshot);
        return false;
    }

    Snapshot_z80_apply(snapshot);
    Snapshot_z80_free(snapshot);
    return true;
}
