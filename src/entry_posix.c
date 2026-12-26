#include <stdio.h>
#include "win_app.h"

// The start on Linux and macOS (entry.c on Windows). On x64 this file is compiled without -mavx2 (see CMakeLists.txt), so it can tell the user
// that BadZX needs AVX2 instead of crashing on the first AVX2 instruction of the rest of the program

int main(int argc, char** argv)
{
#ifdef __x86_64__
    if (!__builtin_cpu_supports("avx2"))
    {
        fprintf(stderr, "BadZX needs a processor with AVX2 support\n(Intel Core 4th generation, AMD Ryzen or newer).\n");
        return 1;
    }
#endif

    return WinApp_main(argc, argv);
}
