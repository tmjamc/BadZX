#ifndef POKES_H
#define POKES_H

#include <stdint.h>
#include <stdbool.h>

// The trainers of a .pok file: groups of changes in the memory, as infinite lives, each one with a name

typedef struct
{
    char* name;
    int first_poke;
    int poke_count;
    bool asks_value; // The user chooses the value of some of its pokes. It's written when the user wants, not turned on and off
} Pokes_Trainer;

#define POKES_PAGE_COUNT 8 // The RAM pages that the format can have, 0 to 7

// What the user wants for a trainer
typedef struct
{
    bool on;   // Without a value
    int value; // With a value: the one to write, or -1 to leave the memory as it is
} Pokes_Change;

// A byte for a new file
typedef struct
{
    const char* name; // Empty to call it as the POKE of BASIC that does the same
    int page;         // Of the RAM, less than POKES_PAGE_COUNT, only for an address in the last 16K, or -1 for what the CPU sees
    uint16_t address;
    uint8_t value;
} Pokes_Value;

extern Pokes_Trainer* Pokes_trainers;
extern int Pokes_trainer_count;

// Replaces the trainers with the ones of a file. Returns false, and keeps them, if it can't be read or has none
bool Pokes_load(const char* file_name);
void Pokes_clean_up(void);

// The text of a file with a trainer for each value. To be freed with free(). NULL without memory
char* Pokes_make_file(const Pokes_Value* values, int count);

// Whether all its addresses are RAM in this model
bool Pokes_is_available(int trainer);

// It was turned on, and the game hasn't changed its values since then
bool Pokes_is_on(int trainer);

// The value in the memory of the first poke that asks for it, or -1 if there is none or it isn't RAM in this model
int Pokes_get_value(int trainer);

// Writes in the memory what the user wants, with one change for each trainer. The trainers that are off get their previous values back
void Pokes_apply(const Pokes_Change* changes);

// After a reset or a snapshot, which replace the memory: all the trainers are off
void Pokes_forget_changes(void);

// What each trainer has written, for going back to a saved memory. NULL if there are no trainers or no memory for it. To be freed with free()
void* Pokes_get_state(void);

// After the memory was replaced with the one of then. Does nothing with NULL, or if another file was loaded since then
void Pokes_set_state(const void* saved);

#endif
