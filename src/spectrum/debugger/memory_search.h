#ifndef MEMORY_SEARCH_H
#define MEMORY_SEARCH_H

#include <stdint.h>
#include <stdbool.h>

// Looks for the place of the RAM where a program keeps something, as the lives: each search leaves fewer places. The ones that the user
// chooses are values, which can be changed, frozen or saved as pokes

#define MEMORY_SEARCH_VALUES_MAX 32
#define MEMORY_SEARCH_NAME_SIZE  40

typedef enum
{
    MEMORY_SEARCH_EQUAL,     // To a value
    MEMORY_SEARCH_ANY,
    MEMORY_SEARCH_CHANGED,   // From here, compared with the last search
    MEMORY_SEARCH_UNCHANGED,
    MEMORY_SEARCH_HIGHER,
    MEMORY_SEARCH_LOWER
} Memory_SearchKind;

typedef struct
{
    int page; // Of the RAM
    uint16_t offset;
} Memory_SearchPlace;

typedef struct
{
    Memory_SearchPlace place;
    uint8_t value; // The one that the user wants
    bool frozen;   // It's written in each frame
    char name[MEMORY_SEARCH_NAME_SIZE];
} Memory_SearchValue;

extern bool Memory_search_started;
extern int Memory_search_count; // The places found
extern Memory_SearchValue Memory_search_values[MEMORY_SEARCH_VALUES_MAX];
extern int Memory_search_value_count;

// The first search looks in all the RAM, and the next ones only in what was found. Returns false without memory for it
bool Memory_search_run(Memory_SearchKind kind, uint8_t value);
void Memory_search_restart(void);
void Memory_search_clean_up(void);

Memory_SearchPlace Memory_search_get_place(int index);
uint8_t Memory_search_get_previous(Memory_SearchPlace place); // In the last search
uint8_t Memory_search_read(Memory_SearchPlace place);
// Where the CPU sees it, or would see it with its page in the last 16K
uint16_t Memory_search_get_address(Memory_SearchPlace place);

// With the value that it has now. Returns its index, also if it was already there, or -1 if there are too many
int Memory_search_add_value(Memory_SearchPlace place);
void Memory_search_remove_value(int index);
void Memory_search_write_value(int index, uint8_t value);
void Memory_search_set_frozen(int index, bool frozen);

// At the start of each frame. A recording has its own values, so there nothing is frozen any more
void Memory_search_write_frozen(void);

// After a reset or a snapshot: nothing is frozen, and with another RAM the search and the values are forgotten
void Memory_search_machine_replaced(void);

// The values that a .pok file can have: not the ones in the last 128K of the Scorpion
int Memory_search_get_poke_count(void);

// Those values as a .pok file, with a trainer for each one. To be freed with free(). NULL without memory
char* Memory_search_make_pokes(void);

#endif
