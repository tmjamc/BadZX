#ifndef STR_H
#define STR_H

#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "compiler.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

static inline char* string_copy_n(const char* text, size_t length)
{
    const char* end = memchr(text, '\0', length);
    if (end != NULL)
    {
        length = (size_t)(end - text);
    }

    char* copy = malloc(length + 1);
    if (copy != NULL)
    {
        memcpy(copy, text, length);
        copy[length] = '\0';
    }
    return copy;
}

static inline char* string_copy(const char* text)
{
    return string_copy_n(text, strlen(text));
}

static inline char* string_format(const char* format, ...)
{
    va_list args;

    va_start(args, format);
    const int length = vsnprintf(NULL, 0, format, args);
    va_end(args);

    if (length < 0)
    {
        return NULL;
    }

    char* text = malloc((size_t)length + 1);
    if (text != NULL)
    {
        va_start(args, format);
        vsnprintf(text, (size_t)length + 1, format, args);
        va_end(args);
    }
    return text;
}

static inline int string_count_char_occurrences(const char* text, char c)
{
    int count = 0;
    while (*text)
    {
        count += (*text++ == c);
    }
    return count;
}

#endif
