#include <stdbool.h>
#include <stdlib.h>
#include <intrin.h>
#include <immintrin.h>
#include <windows.h>
#include "win_app.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

// This file is compiled without /arch:AVX2 (see CMakeLists.txt), so it runs on any x64 CPU and can tell the user
// that BadZX needs AVX2 instead of crashing on the first AVX2 instruction of the rest of the program.

#define CPUID_1_ECX_OSXSAVE     0x08000000
#define CPUID_1_ECX_AVX         0x10000000
#define CPUID_7_EBX_AVX2        0x00000020
#define XCR0_SSE_AVX_STATE      0x06

#define AVX2_REQUIRED_MESSAGE   "BadZX needs a processor with AVX2 support\n(Intel Core 4th generation, AMD Ryzen or newer)."

// AVX2 needs the CPU flag and the OS saving the YMM registers (OSXSAVE + XCR0 bits 1 and 2)
static bool cpu_has_avx2(void)
{
    int info[4];

    __cpuid(info, 0);
    if (info[0] < 7)
    {
        return false;
    }

    __cpuid(info, 1);
    if ((info[2] & CPUID_1_ECX_OSXSAVE) == 0 || (info[2] & CPUID_1_ECX_AVX) == 0)
    {
        return false;
    }

    if ((_xgetbv(0) & XCR0_SSE_AVX_STATE) != XCR0_SSE_AVX_STATE)
    {
        return false;
    }

    __cpuidex(info, 7, 0);
    return (info[1] & CPUID_7_EBX_AVX2) != 0;
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE prev_instance, LPSTR cmd_line, int cmd_show)
{
    (void)instance;
    (void)prev_instance;
    (void)cmd_line;
    (void)cmd_show;

    if (!cpu_has_avx2())
    {
        MessageBoxA(NULL, AVX2_REQUIRED_MESSAGE, "BadZX", MB_OK | MB_ICONERROR);
        return 1;
    }

    return WinApp_main(__argc, __argv);
}
