#include "game_names.h"

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "code_page.h"
#include "paths.h"
#include "platform.h"
#include "compiler.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define WORDS_MAX 32

typedef struct
{
    char text[GAME_NAMES_SIZE * 2]; // The words, each one with its final zero
    const char* words[WORDS_MAX];
    int count;
} Words;

// At the end of a name, followed by one word: Side A, Part 2, Tape 1
static const char* NUMBERED_PARTS[] = { "side", "part", "tape", "disk", "disc", "release", "cara", "parte" };

// At the end of a name, alone
static const char* EXTRAS[] = { "48k", "128k", "48", "128", "copy", "alternate", "small case", "medium case", "large case" };

static const char* ARTICLES[] = { "the", "a", "an", "el", "la", "los", "las" };

// Without the ones of a letter, which can be another thing
static const char* ROMAN_NUMBERS[][2] = { {"ii", "2"}, {"iii", "3"}, {"iv", "4"}, {"vi", "6"}, {"vii", "7"}, {"viii", "8"}, {"ix", "9"} };

static bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static bool is_lower(char c)
{
    return c >= 'a' && c <= 'z';
}

static bool is_upper(char c)
{
    return c >= 'A' && c <= 'Z';
}

static bool is_separator(char c)
{
    return c == ' ' || c == '-' || c == '_' || c == '.' || c == ',';
}

// Without the spaces and the dashes of its end
static size_t trim_end(char* text, size_t length)
{
    while (length > 0 && is_separator(text[length - 1]))
    {
        length--;
    }
    text[length] = '\0';
    return length;
}

// The text ends with that, as a word or words of their own, and there is something before
static bool ends_with(const char* text, size_t length, const char* end)
{
    const size_t end_length = strlen(end);
    return length > end_length && is_separator(text[length - end_length - 1]) && _strnicmp(text + length - end_length, end, end_length) == 0;
}

// Takes one thing out of the end of the name. Returns the new length
static size_t remove_extra(char* text, size_t length)
{
    for (size_t i = 0; i < sizeof(EXTRAS) / sizeof(EXTRAS[0]); i++)
    {
        if (ends_with(text, length, EXTRAS[i]))
        {
            return trim_end(text, length - strlen(EXTRAS[i]));
        }
    }

    // The last word, short as a letter or a number are: Side Arms isn't a side
    size_t start = length;
    while (start > 0 && !is_separator(text[start - 1]))
    {
        start--;
    }

    if (start > 0 && length - start <= 2)
    {
        const size_t before = start - 1;
        for (size_t i = 0; i < sizeof(NUMBERED_PARTS) / sizeof(NUMBERED_PARTS[0]); i++)
        {
            if (ends_with(text, before, NUMBERED_PARTS[i]))
            {
                return trim_end(text, before - strlen(NUMBERED_PARTS[i]));
            }
        }
    }

    return length;
}

void Game_names_get_title(const char* file_name, char title[GAME_NAMES_SIZE])
{
    const char* name = Paths_get_file_name(file_name);

    size_t name_length = strlen(name);
    if (name_length > 3 && _stricmp(name + name_length - 3, ".gz") == 0)
    {
        name_length -= 3;
    }

    for (size_t i = name_length; i > 1; i--)
    {
        if (name[i - 1] == '.')
        {
            name_length = i - 1;
            break;
        }
    }

    size_t length = 0;
    for (size_t i = 0; i < name_length && length < GAME_NAMES_SIZE - 2; i++)
    {
        const char c = name[i];

        // What follows is the year, the publisher, the release...
        if ((c == '(' || c == '[') && length > 0)
        {
            break;
        }

        // The names of the old World of Spectrum have no spaces: SabreWulf, PCBDesigner, Rugby128
        const bool starts_word = i > 0 && ((is_lower(name[i - 1]) && (is_upper(c) || is_digit(c)))
            || (is_upper(name[i - 1]) && is_upper(c) && i + 1 < name_length && is_lower(name[i + 1])));
        if (starts_word)
        {
            title[length++] = ' ';
        }

        title[length++] = c == '_' ? ' ' : c;
    }

    // A long name could be cut inside a character
    title[length] = '\0';
    if (length >= GAME_NAMES_SIZE - 2)
    {
        while (length > 0 && !Code_page_is_utf8(title))
        {
            title[--length] = '\0';
        }
    }

    length = trim_end(title, length);
    for (;;)
    {
        const size_t new_length = remove_extra(title, length);
        if (new_length == length)
        {
            break;
        }
        length = new_length;
    }
}

static bool is_article(const char* word)
{
    for (size_t i = 0; i < sizeof(ARTICLES) / sizeof(ARTICLES[0]); i++)
    {
        if (strcmp(word, ARTICLES[i]) == 0)
        {
            return true;
        }
    }
    return false;
}

static bool is_combining_accent(uint32_t character)
{
    return character >= 0x300 && character < 0x370;
}

// A letter in lower case without its accent, as the titles of ZXDB have them or not: La Abadia del Crimen
static uint32_t remove_accent(uint32_t character)
{
    // The ones of cp1252 from 0xe0. The spaces stay as they are
    static const char LETTERS[] = "aaaaaa ceeeeiiii nooooo ouuuuy y";

    // The letters that aren't in cp1252 become a similar one, or ?
    const uint8_t similar = (uint8_t)Code_page_unicode_to_cp1252(character);
    if (similar >= 0xe0 && LETTERS[similar - 0xe0] != ' ')
    {
        return (uint8_t)LETTERS[similar - 0xe0];
    }

    switch (similar)
    {
        case 0x9a: return 's';
        case 0x9e: return 'z';
        default:   return is_lower((char)similar) ? similar : character;
    }
}

static void split_words(const char* text, Words* words)
{
    size_t length = 0;
    bool in_word = false;
    words->count = 0;

    for (;;)
    {
        uint32_t character;
        text += Code_page_read_utf8(text, &character);

        // Joined: Chase H.Q. and Chase HQ, Knight's and Knights. macOS has the accents of the names apart from their letters
        if (character == '\'' || character == '.' || character == 0x2019 || is_combining_accent(character))
        {
            continue;
        }

        const bool is_letter = character >= 0x80 || (character != 0 && (is_digit((char)character) || is_lower((char)character) || is_upper((char)character)));
        if (is_letter && length < sizeof(words->text) - CODE_PAGE_UTF8_MAX_LENGTH - 1 && (in_word || words->count < WORDS_MAX))
        {
            if (!in_word)
            {
                words->words[words->count++] = words->text + length;
                in_word = true;
            }
            length += Code_page_write_utf8(remove_accent(Platform_lower_case(character)), words->text + length);
        }
        else if (in_word)
        {
            words->text[length++] = '\0';
            in_word = false;
        }

        if (character == '&' && words->count < WORDS_MAX)
        {
            words->words[words->count++] = "and";
        }

        if (character == 0)
        {
            break;
        }
    }

    // Hobbit, The
    if (words->count > 1 && is_article(words->words[words->count - 1]))
    {
        words->count--;
    }
    if (words->count > 1 && is_article(words->words[0]))
    {
        words->count--;
        memmove((void*)words->words, words->words + 1, (size_t)words->count * sizeof(words->words[0]));
    }

    for (int i = 0; i < words->count; i++)
    {
        for (size_t j = 0; j < sizeof(ROMAN_NUMBERS) / sizeof(ROMAN_NUMBERS[0]); j++)
        {
            if (strcmp(words->words[i], ROMAN_NUMBERS[j][0]) == 0)
            {
                words->words[i] = ROMAN_NUMBERS[j][1];
                break;
            }
        }
    }
}

// The same letters, whatever the spaces are
static bool are_same(const Words* words, const Words* other)
{
    int i = 0;
    int j = 0;
    const char* text = words->count > 0 ? words->words[0] : "";
    const char* other_text = other->count > 0 ? other->words[0] : "";

    for (;;)
    {
        while (*text == '\0' && i + 1 < words->count)
        {
            text = words->words[++i];
        }
        while (*other_text == '\0' && j + 1 < other->count)
        {
            other_text = other->words[++j];
        }

        if (*text != *other_text)
        {
            return false;
        }
        if (*text == '\0')
        {
            return true;
        }

        text++;
        other_text++;
    }
}

static bool has_all_words(const Words* words, const Words* wanted)
{
    for (int i = 0; i < wanted->count; i++)
    {
        bool found = false;
        for (int j = 0; j < words->count && !found; j++)
        {
            found = strcmp(wanted->words[i], words->words[j]) == 0;
        }
        if (!found)
        {
            return false;
        }
    }
    return true;
}

Game_NamesLikeness Game_names_compare(const char* title, const char* other_title)
{
    Words words;
    Words other_words;
    split_words(title, &words);
    split_words(other_title, &other_words);

    if (words.count == 0 || other_words.count == 0)
    {
        return GAME_NAMES_DIFFERENT;
    }

    if (are_same(&words, &other_words))
    {
        return GAME_NAMES_SAME;
    }

    return has_all_words(&words, &other_words) || has_all_words(&other_words, &words) ? GAME_NAMES_SIMILAR : GAME_NAMES_DIFFERENT;
}
