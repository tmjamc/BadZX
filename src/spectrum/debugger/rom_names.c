#include "rom_names.h"

#include <stddef.h>
#include "models.h"
#include "memory.h"
#include "resources.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// The ROMs with the BASIC of the 48K have nearly the same routines at the same addresses, so they share a table
#define BASIC_48_ROM         0x01
#define BASIC_128_ROM        0x02
#define BASIC_PLUS2_ROM      0x04
#define BASIC_PLUS3_ROM      0x08
#define BASIC_INVES_ROM      0x10

// The Scorpion has the two ROMs of the 128K with a few changes, so both share the entries of the 128K but these:
#define BASIC_SCORPION_ROM   0x20
#define BASIC_NO_SCORPION    0x40 // In the 128K and not in the Scorpion
#define EDITOR_128_ROM       0x01
#define EDITOR_SCORPION_ROM  0x02
#define EDITOR_NO_SCORPION   0x04
#define ONLY_ROM             0x01

#define TABLE(entries)       entries, (int)(sizeof(entries) / sizeof(entries[0]))

typedef struct
{
    uint16_t address;
    uint8_t roms; // The ROMs of the table that have it, as bits
    uint8_t kind;
    const char* name;
} Entry;

typedef struct
{
    int rom_resource_id;
    const Entry* entries;
    int count;
    uint8_t rom; // Its bits: an entry with any of them is in this ROM
} RomTable;

#include "rom_names_tables.h"

static const RomTable TABLES[] =
{
    { IDR_ROM_48K,        TABLE(BASIC_48),     BASIC_48_ROM },
    { IDR_ROM_128K_0,     TABLE(EDITOR_128),   EDITOR_128_ROM | EDITOR_NO_SCORPION },
    { IDR_ROM_128K_1,     TABLE(BASIC_48),     BASIC_128_ROM | BASIC_NO_SCORPION },
    { IDR_ROM_PLUS2_0,    TABLE(EDITOR_PLUS2), ONLY_ROM },
    { IDR_ROM_PLUS2_1,    TABLE(BASIC_48),     BASIC_PLUS2_ROM },
    { IDR_ROM_PLUS3_0,    TABLE(EDITOR_PLUS3), ONLY_ROM },
    { IDR_ROM_PLUS3_1,    TABLE(SYNTAX_PLUS3), ONLY_ROM },
    { IDR_ROM_PLUS3_2,    TABLE(DOS_PLUS3),    ONLY_ROM },
    { IDR_ROM_PLUS3_3,    TABLE(BASIC_48),     BASIC_PLUS3_ROM },
    { IDR_ROM_PENTAGON_0, TABLE(EDITOR_128),   EDITOR_128_ROM | EDITOR_NO_SCORPION },
    { IDR_ROM_PENTAGON_1, TABLE(BASIC_48),     BASIC_128_ROM | BASIC_NO_SCORPION },
    { IDR_ROM_INVES,      TABLE(BASIC_48),     BASIC_INVES_ROM },
    { IDR_ROM_SCORPION_0, TABLE(EDITOR_128),   EDITOR_128_ROM | EDITOR_SCORPION_ROM },
    { IDR_ROM_SCORPION_1, TABLE(BASIC_48),     BASIC_128_ROM | BASIC_SCORPION_ROM }
};

static const RomTable* get_table(void)
{
    const Memory_Page page = Memory_get_page(0);
    if (page.type != MEMORY_PAGE_ROM || Model_current->rom_pages[page.number] != NULL)
    {
        return NULL;
    }

    const int id = Model_current->rom_resource_ids[page.number];
    for (size_t i = 0; i < sizeof(TABLES) / sizeof(TABLES[0]); i++)
    {
        if (TABLES[i].rom_resource_id == id)
        {
            return &TABLES[i];
        }
    }

    return NULL;
}

bool Rom_names_find(uint16_t address, Rom_NamesPlace* place)
{
    const RomTable* table = address < MODEL_ROM_PAGE_SIZE ? get_table() : NULL;
    if (table == NULL)
    {
        return false;
    }

    // The first entry after the address
    int next = 0;
    int last = table->count;
    while (next < last)
    {
        const int middle = (next + last) / 2;
        if (table->entries[middle].address <= address)
        {
            next = middle + 1;
        }
        else
        {
            last = middle;
        }
    }

    // All the ROMs have one at 0
    int i = next - 1;
    while (i >= 0 && !(table->entries[i].roms & table->rom))
    {
        i--;
    }
    while (next < table->count && !(table->entries[next].roms & table->rom))
    {
        next++;
    }
    if (i < 0)
    {
        return false;
    }

    const Entry* entry = &table->entries[i];
    place->kind = (Rom_NamesKind)entry->kind;
    place->name = entry->name;
    place->start = entry->address;
    place->end = next < table->count ? table->entries[next].address : MODEL_ROM_PAGE_SIZE;
    return true;
}
