#include "md5.h"

#include <string.h>

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define BLOCK_LENGTH  64
#define LENGTH_OFFSET 56 // Of the length of the data, in the last block

static const uint8_t SHIFTS[4][4] = { {7, 12, 17, 22}, {5, 9, 14, 20}, {4, 11, 16, 23}, {6, 10, 15, 21} };

// The integer part of 2^32 * abs(sin(i + 1))
static const uint32_t SINES[64] =
{
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
    0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
    0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
    0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
    0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
    0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391
};

static uint32_t read_uint32(const uint8_t* data)
{
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 | (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

static void add_block(uint32_t state[4], const uint8_t* block)
{
    uint32_t a = state[0];
    uint32_t b = state[1];
    uint32_t c = state[2];
    uint32_t d = state[3];

    for (int i = 0; i < 64; i++)
    {
        uint32_t mix;
        int word;

        switch (i / 16)
        {
            case 0:
                mix = (b & c) | (~b & d);
                word = i;
                break;

            case 1:
                mix = (d & b) | (~d & c);
                word = (5 * i + 1) % 16;
                break;

            case 2:
                mix = b ^ c ^ d;
                word = (3 * i + 5) % 16;
                break;

            default:
                mix = c ^ (b | ~d);
                word = 7 * i % 16;
                break;
        }

        const uint32_t sum = a + mix + SINES[i] + read_uint32(block + word * 4);
        const int shift = SHIFTS[i / 16][i % 4];

        a = d;
        d = c;
        c = b;
        b += sum << shift | sum >> (32 - shift);
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
}

void Md5_calculate(const uint8_t* data, size_t length, uint8_t md5[MD5_LENGTH])
{
    uint32_t state[4] = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476 };

    const size_t rest = length % BLOCK_LENGTH;
    for (size_t i = 0; i < length - rest; i += BLOCK_LENGTH)
    {
        add_block(state, data + i);
    }

    // The end: a bit, zeros and the length in bits
    uint8_t end[BLOCK_LENGTH * 2] = { 0 };
    if (rest > 0)
    {
        memcpy(end, data + length - rest, rest);
    }
    end[rest] = 0x80;

    const size_t end_length = rest < LENGTH_OFFSET ? BLOCK_LENGTH : BLOCK_LENGTH * 2;
    const uint64_t bits = (uint64_t)length * 8;
    for (int i = 0; i < 8; i++)
    {
        end[end_length - 8 + i] = (uint8_t)(bits >> (i * 8));
    }

    for (size_t i = 0; i < end_length; i += BLOCK_LENGTH)
    {
        add_block(state, end + i);
    }

    for (int i = 0; i < MD5_LENGTH; i++)
    {
        md5[i] = (uint8_t)(state[i / 4] >> (i % 4 * 8));
    }
}
