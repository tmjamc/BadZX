#include "pokes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "file.h"
#include "memory.h"
#include "models.h"
#include "str.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define MAX_FILE_SIZE    0x10000
#define ASK_VALUE        256
#define BANK_PAGE        0x07
#define BANK_IGNORE      0x08 // The address is the one that the CPU sees
#define PAGED_ADDRESS    0xc000 // The bank is only for the addresses from here
#define PAGE_OFFSET_MASK 0x3fff
#define UNNAMED_TRAINER  "(No name)"
#define TRAINER_TEXT_MAX 64 // Besides its name

typedef struct
{
    uint16_t address;
    uint8_t bank;
    int value;         // Or ASK_VALUE
    uint8_t original;  // The one of the file, 0 if it isn't known
    uint8_t written;
    uint8_t previous;  // The one replaced by written
    bool is_written;   // By the trainer, in the current memory
} Poke;

typedef struct
{
    Pokes_Trainer* trainers;
    int trainer_count;
    Poke* pokes;
    int poke_count;
} PokeFile;

typedef struct
{
    uint32_t load_number;
    Poke pokes[];
} SavedState;

Pokes_Trainer* Pokes_trainers = NULL;
int Pokes_trainer_count = 0;

static Poke* pokes = NULL;
static int poke_count = 0;
static uint32_t load_number = 0; // Of the current file, to know the saved states of another one

static void free_trainers(Pokes_Trainer* trainers, int count)
{
    for (int i = 0; i < count; i++)
    {
        free(trainers[i].name);
    }
    free(trainers);
}

// The control characters are icons and fonts in the texts of the UI
static char* copy_name(const char* text)
{
    while (*text && (uint8_t)*text <= ' ')
    {
        text++;
    }

    char* name = string_copy(*text ? text : UNNAMED_TRAINER);
    if (name == NULL)
    {
        return NULL;
    }

    size_t length = strlen(name);
    for (size_t i = 0; i < length; i++)
    {
        if ((uint8_t)name[i] < ' ' || name[i] == 0x7f)
        {
            name[i] = ' ';
        }
    }

    while (length > 1 && name[length - 1] == ' ')
    {
        name[--length] = '\0';
    }
    return name;
}

static bool add_trainer(PokeFile* file, const char* name)
{
    // One without pokes is only a text: the next one takes its place
    if (file->trainer_count > 0 && file->trainers[file->trainer_count - 1].poke_count == 0)
    {
        free(file->trainers[--file->trainer_count].name);
    }

    Pokes_Trainer* trainers = realloc(file->trainers, (file->trainer_count + 1) * sizeof(Pokes_Trainer));
    if (trainers == NULL)
    {
        return false;
    }
    file->trainers = trainers;

    char* copy = copy_name(name);
    if (copy == NULL)
    {
        return false;
    }

    trainers[file->trainer_count++] = (Pokes_Trainer){ copy, file->poke_count, 0, false };
    return true;
}

// Reads up to count numbers, and returns how many there were
static int read_numbers(const char* text, long* numbers, int count)
{
    int found = 0;
    while (found < count)
    {
        char* end;
        numbers[found] = strtol(text, &end, 10);
        if (end == text)
        {
            break;
        }
        text = end;
        found++;
    }
    return found;
}

static bool add_poke(PokeFile* file, const char* text)
{
    // Bank, address, value and the original value
    long numbers[4] = { 0 };
    if (read_numbers(text, numbers, 4) < 3 || numbers[0] < 0 || numbers[0] > (BANK_IGNORE | BANK_PAGE) || numbers[1] < 0 || numbers[1] > 0xffff || numbers[2] < 0 || numbers[2] > ASK_VALUE)
    {
        return true; // Ignored
    }

    if (file->trainer_count == 0 && !add_trainer(file, ""))
    {
        return false;
    }

    Pokes_Trainer* trainer = &file->trainers[file->trainer_count - 1];
    const Poke poke =
    {
        .address = (uint16_t)numbers[1],
        .bank = (uint8_t)numbers[0],
        .value = (int)numbers[2],
        .original = numbers[3] > 0 && numbers[3] <= 0xff ? (uint8_t)numbers[3] : 0
    };

    // Many trainers "on/off" have the same address twice: the first value turns it on, and the second one is the original
    for (int i = trainer->first_poke; i < file->poke_count; i++)
    {
        if (file->pokes[i].address == poke.address && file->pokes[i].bank == poke.bank)
        {
            if (file->pokes[i].original == 0 && poke.value != ASK_VALUE)
            {
                file->pokes[i].original = (uint8_t)poke.value;
            }
            return true;
        }
    }

    Poke* new_pokes = realloc(file->pokes, (file->poke_count + 1) * sizeof(Poke));
    if (new_pokes == NULL)
    {
        return false;
    }

    file->pokes = new_pokes;
    file->pokes[file->poke_count++] = poke;
    trainer->poke_count++;
    return true;
}

// N: the name of a trainer. M: a poke. Z: its last poke. Y: the end of the file. The other lines are ignored
static bool parse(PokeFile* file, char* text)
{
    bool ended = false; // The last trainer has its Z

    while (*text)
    {
        char* line = text;
        text += strcspn(text, "\r\n");
        if (*text)
        {
            *text++ = '\0';
        }

        bool ok = true;
        switch (line[0])
        {
            case 'N':
            case 'n':
                ok = add_trainer(file, line + 1);
                ended = false;
                break;

            case 'M':
            case 'm':
            case 'Z':
            case 'z':
                if (ended)
                {
                    ok = add_trainer(file, "");
                }
                ok = ok && add_poke(file, line + 1);
                ended = line[0] == 'Z' || line[0] == 'z';
                break;

            case 'Y':
            case 'y':
                return true;
        }

        if (!ok)
        {
            return false;
        }
    }
    return true;
}

// The RAM page of a poke, or -1 if the address is the one that the CPU sees
static int get_page(const Poke* poke)
{
    return (poke->bank & BANK_IGNORE) == 0 && poke->address >= PAGED_ADDRESS && Model_current->paging_enabled ? poke->bank & BANK_PAGE : -1;
}

static bool is_ram(const Poke* poke)
{
    return get_page(poke) != -1 || Memory_is_ram(poke->address);
}

static uint8_t read_memory(const Poke* poke)
{
    const int page = get_page(poke);
    return page != -1 ? Memory_get_ram_page(page)[poke->address & PAGE_OFFSET_MASK] : Memory_read(poke->address);
}

static void write_memory(const Poke* poke, uint8_t value)
{
    const int page = get_page(poke);
    if (page != -1)
    {
        Memory_write_ram_page(page, poke->address & PAGE_OFFSET_MASK, value);
    }
    else
    {
        Memory_write(poke->address, value);
    }
}

// The value is only for the pokes that ask for it
static void write_trainer(const Pokes_Trainer* trainer, uint8_t value)
{
    for (int i = trainer->first_poke; i < trainer->first_poke + trainer->poke_count; i++)
    {
        Poke* poke = &pokes[i];
        const uint8_t current = read_memory(poke);

        poke->written = poke->value == ASK_VALUE ? value : (uint8_t)poke->value;
        poke->previous = current == poke->written && poke->original != 0 ? poke->original : current;
        poke->is_written = true;
        write_memory(poke, poke->written);
    }
}

// Only the bytes that the game hasn't changed since then
static void restore_trainer(const Pokes_Trainer* trainer)
{
    for (int i = trainer->first_poke + trainer->poke_count - 1; i >= trainer->first_poke; i--)
    {
        Poke* poke = &pokes[i];
        if (poke->is_written && is_ram(poke) && read_memory(poke) == poke->written)
        {
            write_memory(poke, poke->previous);
        }
        poke->is_written = false;
    }
}

// One that is off can have some bytes left, if the game or another trainer changed the others
static bool has_written_bytes(const Pokes_Trainer* trainer)
{
    for (int i = trainer->first_poke; i < trainer->first_poke + trainer->poke_count; i++)
    {
        if (pokes[i].is_written)
        {
            return true;
        }
    }
    return false;
}

bool Pokes_load(const char* file_name)
{
    uint8_t* buffer;
    size_t length;
    if (File_read(file_name, MAX_FILE_SIZE, &buffer, &length) != FILE_READ_OK)
    {
        return false;
    }

    char* text = string_copy_n((const char*)buffer, length);
    free(buffer);
    if (text == NULL)
    {
        return false;
    }

    PokeFile file = { 0 };
    const bool ok = parse(&file, text);
    free(text);

    if (file.trainer_count > 0 && file.trainers[file.trainer_count - 1].poke_count == 0)
    {
        free(file.trainers[--file.trainer_count].name);
    }

    if (!ok || file.trainer_count == 0)
    {
        free_trainers(file.trainers, file.trainer_count);
        free(file.pokes);
        return false;
    }

    for (int i = 0; i < file.trainer_count; i++)
    {
        Pokes_Trainer* trainer = &file.trainers[i];
        for (int j = 0; j < trainer->poke_count; j++)
        {
            trainer->asks_value |= file.pokes[trainer->first_poke + j].value == ASK_VALUE;
        }
    }

    Pokes_clean_up();
    Pokes_trainers = file.trainers;
    Pokes_trainer_count = file.trainer_count;
    pokes = file.pokes;
    poke_count = file.poke_count;
    load_number++;
    return true;
}

void Pokes_clean_up(void)
{
    free_trainers(Pokes_trainers, Pokes_trainer_count);
    free(pokes);
    Pokes_trainers = NULL;
    Pokes_trainer_count = 0;
    pokes = NULL;
    poke_count = 0;
}

char* Pokes_make_file(const Pokes_Value* values, int count)
{
    size_t size = TRAINER_TEXT_MAX; // The end of the file
    for (int i = 0; i < count; i++)
    {
        size += strlen(values[i].name) + TRAINER_TEXT_MAX;
    }

    char* text = malloc(size);
    if (text == NULL)
    {
        return NULL;
    }

    size_t length = 0;
    for (int i = 0; i < count; i++)
    {
        const Pokes_Value* v = &values[i];
        if (v->name[0])
        {
            length += (size_t)snprintf(text + length, size - length, "N%s\r\n", v->name);
        }
        else
        {
            length += (size_t)snprintf(text + length, size - length, "NPOKE %u,%u\r\n", v->address, v->value);
        }

        // Its only poke is also the last one. The original value isn't known, as the user can have changed it before
        length += (size_t)snprintf(text + length, size - length, "Z %d %u %u 0\r\n", v->page == -1 ? BANK_IGNORE : v->page, v->address, v->value);
    }
    snprintf(text + length, size - length, "Y\r\n");
    return text;
}

bool Pokes_is_available(int trainer)
{
    const Pokes_Trainer* t = &Pokes_trainers[trainer];
    for (int i = t->first_poke; i < t->first_poke + t->poke_count; i++)
    {
        if (!is_ram(&pokes[i]))
        {
            return false;
        }
    }
    return true;
}

bool Pokes_is_on(int trainer)
{
    const Pokes_Trainer* t = &Pokes_trainers[trainer];
    for (int i = t->first_poke; i < t->first_poke + t->poke_count; i++)
    {
        const Poke* poke = &pokes[i];
        if (!poke->is_written || !is_ram(poke) || read_memory(poke) != poke->written)
        {
            return false;
        }
    }
    return true;
}

int Pokes_get_value(int trainer)
{
    const Pokes_Trainer* t = &Pokes_trainers[trainer];
    for (int i = t->first_poke; i < t->first_poke + t->poke_count; i++)
    {
        if (pokes[i].value == ASK_VALUE)
        {
            return is_ram(&pokes[i]) ? read_memory(&pokes[i]) : -1;
        }
    }
    return -1;
}

void Pokes_apply(const Pokes_Change* changes)
{
    bool turns_any = false;
    for (int i = 0; i < Pokes_trainer_count; i++)
    {
        turns_any |= !Pokes_trainers[i].asks_value && (changes[i].on ? !Pokes_is_on(i) : has_written_bytes(&Pokes_trainers[i]));
    }

    // Several trainers can write the same byte: they are always written in order and restored backwards, so the first value comes back
    for (int i = Pokes_trainer_count - 1; turns_any && i >= 0; i--)
    {
        if (!Pokes_trainers[i].asks_value)
        {
            restore_trainer(&Pokes_trainers[i]);
        }
    }

    for (int i = 0; i < Pokes_trainer_count; i++)
    {
        const bool asks_value = Pokes_trainers[i].asks_value;
        if ((asks_value ? changes[i].value != -1 : turns_any && changes[i].on) && Pokes_is_available(i))
        {
            write_trainer(&Pokes_trainers[i], (uint8_t)changes[i].value);
        }
    }
}

void Pokes_forget_changes(void)
{
    for (int i = 0; i < Pokes_trainer_count; i++)
    {
        const Pokes_Trainer* trainer = &Pokes_trainers[i];
        for (int j = trainer->first_poke; j < trainer->first_poke + trainer->poke_count; j++)
        {
            pokes[j].is_written = false;
        }
    }
}

void* Pokes_get_state(void)
{
    if (poke_count == 0)
    {
        return NULL;
    }

    const size_t size = (size_t)poke_count * sizeof(Poke);
    SavedState* state = malloc(sizeof(SavedState) + size);
    if (state == NULL)
    {
        return NULL;
    }

    state->load_number = load_number;
    memcpy(state->pokes, pokes, size);
    return state;
}

void Pokes_set_state(const void* saved)
{
    const SavedState* state = saved;
    if (state != NULL && poke_count > 0 && state->load_number == load_number)
    {
        memcpy(pokes, state->pokes, (size_t)poke_count * sizeof(Poke));
    }
}
