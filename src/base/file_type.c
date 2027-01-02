#include "file_type.h"

#include <stddef.h>
#include "paths.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static const struct
{
    const char* extension;
    uint32_t type;
} EXTENSIONS[] = // The ones of the open window are also in Info.plist, for the Finder
{
    { "tap", FILE_TYPE_TAP },
    { "tzx", FILE_TYPE_TZX },
    { "pzx", FILE_TYPE_PZX },
    { "csw", FILE_TYPE_CSW },
    { "wav", FILE_TYPE_WAV },
    { "trd", FILE_TYPE_TRD },
    { "scl", FILE_TYPE_SCL },
    { "dsk", FILE_TYPE_DSK },
    { "z80", FILE_TYPE_Z80 },
    { "sna", FILE_TYPE_SNA },
    { "szx", FILE_TYPE_SZX },
    { "sp",  FILE_TYPE_SP },
    { "sem", FILE_TYPE_SEM },
    { "rzx", FILE_TYPE_RZX },
    { "pok", FILE_TYPE_POK },
    { "rom", FILE_TYPE_ROM },
    { "bin", FILE_TYPE_ROM },
    { "img", FILE_TYPE_CARD },
    { "mmc", FILE_TYPE_CARD }
};

uint32_t File_type_get(const char* file_name)
{
    for (size_t i = 0; i < sizeof(EXTENSIONS) / sizeof(EXTENSIONS[0]); i++)
    {
        if (Paths_has_file_extension(file_name, EXTENSIONS[i].extension))
        {
            return EXTENSIONS[i].type;
        }
    }

    return 0;
}
