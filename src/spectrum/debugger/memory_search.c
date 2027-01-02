#include "memory_search.h"

#include <stdlib.h>
#include <string.h>
#include "compiler.h"
#include "memory.h"
#include "models.h"
#include "pokes.h"
#include "rzx.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define PAGE_SIZE     0x4000
#define BANK_COUNT    4
#define LAST_BANK     3
#define PAGE_AT_4000  5 // With paging, the pages that the CPU always sees
#define PAGE_AT_8000  2

bool Memory_search_started = false;
int Memory_search_count = 0;
Memory_SearchValue Memory_search_values[MEMORY_SEARCH_VALUES_MAX];
int Memory_search_value_count = 0;

static uint32_t* places = NULL;   // Page * PAGE_SIZE + offset
static uint8_t* previous = NULL;  // All the RAM in the last search
static int ram_pages_count = 0;   // Of the model when the search or the first value was made
static bool ram_has_paging = false;

// The bank of a page without paging, or -1 if the CPU can't read it, as the one under the ROM of the Inves
static int find_bank(int page)
{
    for (int bank = 0; bank < BANK_COUNT; bank++)
    {
        const Memory_Page mapped = Memory_get_page(bank);
        if (mapped.type == MEMORY_PAGE_RAM && mapped.number == page)
        {
            return bank;
        }
    }
    return -1;
}

static void keep_ram_type(void)
{
    ram_pages_count = Model_current->ram_pages_count;
    ram_has_paging = Model_current->paging_enabled;
}

#pragma region Search
static bool start(void)
{
    keep_ram_type();

    const size_t size = (size_t)ram_pages_count * PAGE_SIZE;
    places = malloc(size * sizeof(uint32_t));
    previous = calloc(size, 1);
    if (places == NULL || previous == NULL)
    {
        Memory_search_restart();
        return false;
    }

    for (int page = 0; page < ram_pages_count; page++)
    {
        if (!ram_has_paging && find_bank(page) == -1)
        {
            continue;
        }

        for (int offset = 0; offset < PAGE_SIZE; offset++)
        {
            places[Memory_search_count++] = (uint32_t)(page * PAGE_SIZE + offset);
        }
    }

    Memory_search_started = true;
    return true;
}

static bool is_wanted(Memory_SearchKind kind, uint8_t value, uint8_t now, uint8_t before)
{
    switch (kind)
    {
        case MEMORY_SEARCH_EQUAL:     return now == value;
        case MEMORY_SEARCH_CHANGED:   return now != before;
        case MEMORY_SEARCH_UNCHANGED: return now == before;
        case MEMORY_SEARCH_HIGHER:    return now > before;
        case MEMORY_SEARCH_LOWER:     return now < before;
        default:                      return true;
    }
}

bool Memory_search_run(Memory_SearchKind kind, uint8_t value)
{
    if (!Memory_search_started && !start())
    {
        return false;
    }

    int count = 0;
    for (int i = 0; i < Memory_search_count; i++)
    {
        const uint8_t now = Memory_search_read(Memory_search_get_place(i));
        if (is_wanted(kind, value, now, previous[places[i]]))
        {
            places[count++] = places[i];
        }
    }
    Memory_search_count = count;

    for (int page = 0; page < ram_pages_count; page++)
    {
        const uint8_t* ram = Memory_get_ram_page(page);
        if (ram != NULL)
        {
            memcpy(previous + page * PAGE_SIZE, ram, PAGE_SIZE);
        }
    }
    return true;
}

void Memory_search_restart(void)
{
    free(places);
    free(previous);
    places = NULL;
    previous = NULL;
    Memory_search_count = 0;
    Memory_search_started = false;
}

void Memory_search_clean_up(void)
{
    Memory_search_restart();
    Memory_search_value_count = 0;
}

Memory_SearchPlace Memory_search_get_place(int index)
{
    return (Memory_SearchPlace){ (int)(places[index] / PAGE_SIZE), (uint16_t)(places[index] % PAGE_SIZE) };
}

uint8_t Memory_search_get_previous(Memory_SearchPlace place)
{
    return previous[place.page * PAGE_SIZE + place.offset];
}

uint8_t Memory_search_read(Memory_SearchPlace place)
{
    // The model changes a moment before its memory, and the new one can have fewer pages
    const uint8_t* ram = Memory_get_ram_page(place.page);
    return ram != NULL ? ram[place.offset] : 0;
}

uint16_t Memory_search_get_address(Memory_SearchPlace place)
{
    int bank = LAST_BANK;
    if (!Model_current->paging_enabled)
    {
        bank = max(find_bank(place.page), 0);
    }
    else if (place.page == PAGE_AT_4000)
    {
        bank = 1;
    }
    else if (place.page == PAGE_AT_8000)
    {
        bank = 2;
    }
    return (uint16_t)(bank * PAGE_SIZE + place.offset);
}
#pragma endregion

#pragma region Values
int Memory_search_add_value(Memory_SearchPlace place)
{
    for (int i = 0; i < Memory_search_value_count; i++)
    {
        const Memory_SearchPlace* other = &Memory_search_values[i].place;
        if (other->page == place.page && other->offset == place.offset)
        {
            return i;
        }
    }

    if (Memory_search_value_count == MEMORY_SEARCH_VALUES_MAX)
    {
        return -1;
    }

    keep_ram_type();
    Memory_search_values[Memory_search_value_count] = (Memory_SearchValue){ .place = place, .value = Memory_search_read(place) };
    return Memory_search_value_count++;
}

void Memory_search_remove_value(int index)
{
    Memory_search_value_count--;
    memmove(&Memory_search_values[index], &Memory_search_values[index + 1], (size_t)(Memory_search_value_count - index) * sizeof(Memory_SearchValue));
}

void Memory_search_write_value(int index, uint8_t value)
{
    Memory_SearchValue* v = &Memory_search_values[index];
    v->value = value;
    Memory_write_ram_page(v->place.page, v->place.offset, value);
}

void Memory_search_set_frozen(int index, bool frozen)
{
    Memory_search_values[index].frozen = frozen;
    if (frozen)
    {
        Memory_search_write_value(index, Memory_search_values[index].value);
    }
}

static void unfreeze(void)
{
    for (int i = 0; i < Memory_search_value_count; i++)
    {
        Memory_search_values[i].frozen = false;
    }
}

void Memory_search_write_frozen(void)
{
    if (Rzx_playing || Rzx_recording)
    {
        unfreeze();
        return;
    }

    for (int i = 0; i < Memory_search_value_count; i++)
    {
        const Memory_SearchValue* v = &Memory_search_values[i];
        if (v->frozen && Memory_search_read(v->place) != v->value)
        {
            Memory_write_ram_page(v->place.page, v->place.offset, v->value);
        }
    }
}

void Memory_search_machine_replaced(void)
{
    unfreeze();
    if (ram_pages_count != Model_current->ram_pages_count || ram_has_paging != Model_current->paging_enabled)
    {
        Memory_search_clean_up();
    }
}

static bool can_be_poke(const Memory_SearchValue* v)
{
    return v->place.page < POKES_PAGE_COUNT;
}

int Memory_search_get_poke_count(void)
{
    int count = 0;
    for (int i = 0; i < Memory_search_value_count; i++)
    {
        count += can_be_poke(&Memory_search_values[i]);
    }
    return count;
}

char* Memory_search_make_pokes(void)
{
    Pokes_Value values[MEMORY_SEARCH_VALUES_MAX];
    int count = 0;
    for (int i = 0; i < Memory_search_value_count; i++)
    {
        const Memory_SearchValue* v = &Memory_search_values[i];
        if (!can_be_poke(v))
        {
            continue;
        }

        const uint16_t address = Memory_search_get_address(v->place);
        const bool is_paged = Model_current->paging_enabled && address >= LAST_BANK * PAGE_SIZE;
        values[count++] = (Pokes_Value){ v->name, is_paged ? v->place.page : -1, address, v->value };
    }
    return Pokes_make_file(values, count);
}
#pragma endregion
