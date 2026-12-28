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

extern Pokes_Trainer* Pokes_trainers;
extern int Pokes_trainer_count;

// Replaces the trainers with the ones of a file. Returns false, and keeps them, if it can't be read or has none
bool Pokes_load(const char* file_name);
void Pokes_clean_up(void);

// It was turned on, and the game hasn't changed its values since then
bool Pokes_is_on(int trainer);

// value is only for the pokes that ask for it. Returns false, without changing anything, if some address isn't RAM in this model
bool Pokes_turn_on(int trainer, uint8_t value);

// The value in the memory of the first poke that asks for it, or -1 if there is none or it isn't RAM in this model
int Pokes_get_value(int trainer);

// Puts back the previous values. Returns false, without changing anything, if they aren't known: the memory already had the pokes
bool Pokes_turn_off(int trainer);

// After a reset or a snapshot, which replace the memory: all the trainers are off
void Pokes_forget_changes(void);

#endif
