#ifndef COMPILER_H
#define COMPILER_H

// The differences between MSVC and the other compilers (GCC and Clang)

#ifdef _MSC_VER

#define FORCE_INLINE __forceinline
#define NO_INLINE    __declspec(noinline)

#else

#include <strings.h>

#define FORCE_INLINE inline __attribute__((always_inline))
#define NO_INLINE    __attribute__((noinline))

#define _stricmp     strcasecmp
#define _strcmpi     strcasecmp
#define _strnicmp    strncasecmp
#define strtok_s     strtok_r

#endif

// Windows.h also defines them
#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif

#ifndef max
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif

#endif
