#include "ula.h"
#include <immintrin.h>
#include <string.h>
#include <limits.h>
#include "models.h"
#include "memory.h"
#include "spectrum.h"
#include "z80.h"
#include "settings.h"
#include "tape_player.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define THROTTLE_SKIPPED_RENDER_FRAMES  10

#define SCREEN_LINES                    192
#define SCREEN_LINE_TACTS               128
#define SCREEN_ATTRIBUTES               0x1800

#define FLASH_FRAME_BIT                 0x10

#define JAILBARS_LEFT_MASK              0xfdf9f9
#define JAILBARS_RIGHT_MASK             0xf9f9fd

#define SNOW_R_BITS                     0x7f

#define PORT_FE_UNUSED_BITS             0xa0
#define PORT_FE_KEY_BITS                0x1f
#define PORT_FE_EAR                     0x40
#define KEYBOARD_ROWS                   8

#define NO_FLOATING_BUS_ADDRESS         -1

#define BORDER_CELL_TACTS               4
#define NO_BORDER_SNOW_TACT             (-BORDER_CELL_TACTS)

#define ULAPLUS_PALETTE_SIZE            64
#define ULAPLUS_GROUP_MASK              0xc0
#define ULAPLUS_GROUP_PALETTE           0x00
#define ULAPLUS_GROUP_MODE              0x40
#define ULAPLUS_SUBGROUP_MASK           0x3f
#define ULAPLUS_MODE_PALETTE_ON         0x01

#define CONTENTION_START_OFFSET         5
#define FLOATING_BUS_START_OFFSET       2
#define FLOATING_BUS_GROUPS_PER_LINE    16

#define ULAPLUS_WIDEN(x) ((((x) << 5) | ((x) << 2) | ((x) >> 1)) & 0xffu)

enum
{
    TACT_KIND_NONE = 0,
    TACT_KIND_SCREEN = 1,
    TACT_KIND_BORDER = 2,
    TACT_KIND_HIRES_BORDER = 3
};

static const uint32_t PALETTE[16] =
{
    0xff000000,   // black
    0xff0100ce,   // blue
    0xffcf0100,   // red
    0xffcf01ce,   // magenta
    0xff00cf15,   // green
    0xff01cfcf,   // cyan
    0xffcfcf15,   // yellow
    0xffcfcfcf,   // white
    0xff000000,   // bright black
    0xff0200fd,   // bright blue
    0xffff0201,   // bright red
    0xffff02fd,   // bright magenta
    0xff00ff1c,   // bright green
    0xff02ffff,   // bright cyan
    0xffffff1d,   // bright yellow
    0xffffffff    // bright white
};

static const uint8_t ULAPLUS_STANDARD_PALETTE[ULAPLUS_PALETTE_SIZE] =
{
    0x00, 0x02, 0x14, 0x16, 0xa0, 0xa2, 0xb4, 0xb6,   // ink,   normal
    0x00, 0x02, 0x14, 0x16, 0xa0, 0xa2, 0xb4, 0xb6,   // paper, normal
    0x00, 0x03, 0x1c, 0x1f, 0xe0, 0xe3, 0xfc, 0xff,   // ink,   bright
    0x00, 0x03, 0x1c, 0x1f, 0xe0, 0xe3, 0xfc, 0xff,   // paper, bright
    0xb6, 0xb4, 0xa2, 0xa0, 0x16, 0x14, 0x02, 0x00,   // ink,   flash
    0xb6, 0xb4, 0xa2, 0xa0, 0x16, 0x14, 0x02, 0x00,   // paper, flash
    0xff, 0xfc, 0xe3, 0xe0, 0x1f, 0x1c, 0x03, 0x00,   // ink,   flash + bright
    0xff, 0xfc, 0xe3, 0xe0, 0x1f, 0x1c, 0x03, 0x00    // paper, flash + bright
};

typedef struct
{
    int screen_buffer_index;
    uint16_t pixel_addr;
    uint16_t attr_addr;
    int16_t floating_bus_address;
    uint8_t kind;
    uint8_t contended_tacts;
} TactInfo;

uint32_t* ULA_frame = NULL;
int ULA_current_tact = 0;
int64_t ULA_tacts = 0;
int ULA_current_frame = 0;
uint8_t ULA_port_data = 0xff;
int64_t ULA_border_snow_tact = NO_BORDER_SNOW_TACT;
uint8_t ULA_border_snow_data = 0x00;

bool ULA_ulaplus_enabled = true;

static int tacts_per_frame;
// The part of the frame that can be contended, from the first T-state to the one after the last
static int contention_start;
static int contention_end;
static int first_byte_pixel_tact_index;
static uint32_t screen_buffer[3][ULA_FRAME_SIZE];
static int screen_buffer_index = 0;
static uint32_t* screen_buffer_ptr = screen_buffer[0];
static TactInfo* tact_info;
static uint32_t attr_ink[0x100];
static uint32_t attr_paper[0x100];
static uint32_t border_color[0x100][0x08];
static int disable_render_counter = 0;
static bool jailbars_requested = false;
static int jailbars_cooldown = 0;
static Model_JailbarsMode jailbars_mode;
static bool non_mreq_contention;
static int snow_pixel_addr;
static int snow_attr_addr;
static int snow_active_phase = 0;
static uint8_t keyboard_rows[KEYBOARD_ROWS];

static bool plus_on;
static uint8_t plus_register;
static uint8_t plus_palette[ULAPLUS_PALETTE_SIZE];
static uint32_t plus_colors[ULAPLUS_PALETTE_SIZE];

static inline void end_frame(void)
{
    ULA_current_tact = 0;
    ULA_current_frame++;

    if (Settings_current.display.gigascreen == SETTINGS_GIGASCREEN_OFF)
    {
        ULA_frame = screen_buffer_ptr;
    }
    else
    {
        const uint32_t* cur_screen_buffer = screen_buffer[screen_buffer_index];
        const uint32_t* prev_screen_buffer = screen_buffer[1 - screen_buffer_index];

        if (Settings_current.display.gigascreen == SETTINGS_GIGASCREEN_LOW)
        {
            const __m256i w_cur  = _mm256_set1_epi16(154);
            const __m256i w_prev = _mm256_set1_epi16(102);
            const __m256i round  = _mm256_set1_epi16(128);
            const __m256i zero   = _mm256_setzero_si256();

            for (int i = 0; i < ULA_FRAME_SIZE; i += 8)
            {
                const __m256i cur  = _mm256_loadu_si256((const __m256i*)(cur_screen_buffer + i));
                const __m256i prev = _mm256_loadu_si256((const __m256i*)(prev_screen_buffer + i));

                __m256i lo = _mm256_add_epi16(_mm256_mullo_epi16(_mm256_unpacklo_epi8(cur, zero), w_cur), _mm256_mullo_epi16(_mm256_unpacklo_epi8(prev, zero), w_prev));
                __m256i hi = _mm256_add_epi16(_mm256_mullo_epi16(_mm256_unpackhi_epi8(cur, zero), w_cur), _mm256_mullo_epi16(_mm256_unpackhi_epi8(prev, zero), w_prev));
                lo = _mm256_srli_epi16(_mm256_add_epi16(lo, round), 8);
                hi = _mm256_srli_epi16(_mm256_add_epi16(hi, round), 8);

                _mm256_storeu_si256((__m256i*)(screen_buffer[2] + i), _mm256_packus_epi16(lo, hi));
            }
        }
        else
        {            
            for (int i = 0; i < ULA_FRAME_SIZE; i += 8)
            {
                __m256i a = _mm256_loadu_si256((const __m256i*)(cur_screen_buffer + i));
                __m256i b = _mm256_loadu_si256((const __m256i*)(prev_screen_buffer + i));
                _mm256_storeu_si256((__m256i*)(screen_buffer[2] + i), _mm256_avg_epu8(a, b));
            }
        }

        ULA_frame = screen_buffer[2];        
    }

    screen_buffer_index = 1 - screen_buffer_index;
    screen_buffer_ptr = screen_buffer[screen_buffer_index];
}

static inline void attribute_colors(uint8_t attr, uint32_t* ink, uint32_t* paper)
{
    if (plus_on)
    {
        const int clut = (attr >> 6) << 4;
        *ink = plus_colors[clut + (attr & 0x07)];
        *paper = plus_colors[clut + 8 + ((attr >> 3) & 0x07)];
    }
    else
    {
        attr &= (ULA_current_frame & FLASH_FRAME_BIT) ? 0xff : 0x7f;
        *ink = attr_ink[attr];
        *paper = attr_paper[attr];
    }
}

static inline void render_screen_cell(uint32_t* ptr, uint16_t pixel_addr, uint16_t attr_addr)
{
    const uint8_t* screen = Memory_screen;
    uint32_t ink, paper;
    attribute_colors(screen[attr_addr], &ink, &paper);

    const __m256i bits = _mm256_setr_epi32(0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01);
    const __m256i is_ink = _mm256_cmpeq_epi32(_mm256_and_si256(_mm256_set1_epi32(screen[pixel_addr]), bits), bits);
    const __m256i colors = _mm256_blendv_epi8(_mm256_set1_epi32((int)paper), _mm256_set1_epi32((int)ink), is_ink);
    _mm256_storeu_si256((__m256i*)ptr, colors);
}

static inline void render_tact(void)
{
    const TactInfo* t = &tact_info[ULA_current_tact];
    uint32_t* ptr = screen_buffer_ptr + t->screen_buffer_index;

    if (t->kind == TACT_KIND_SCREEN)
    {
        if (snow_active_phase != 1)
        {
            render_screen_cell(ptr, t->pixel_addr, t->attr_addr);
        }
        else
        {
            render_screen_cell(ptr, (uint16_t)snow_pixel_addr, (uint16_t)snow_attr_addr);
        }

        if (snow_active_phase)
        {
            snow_active_phase--;
        }
    }
    else
    {
        if (t->kind != TACT_KIND_NONE)
        {
            const uint32_t* border = border_color[ULA_port_data];
            memcpy(ptr, border, t->kind == TACT_KIND_BORDER ? 32 : 8);

            // Inves border snow: the data written to the port is visible for a moment, before it's combined with the RAM.
            // Only in the cell that follows the write, so the writes outside the visible border don't leave any dot
            if (t->kind == TACT_KIND_BORDER && ULA_tacts - ULA_border_snow_tact <= BORDER_CELL_TACTS)
            {
                memcpy(ptr, border_color[ULA_border_snow_data], 8);
            }
        }
    }

    if (jailbars_cooldown)
    {
        jailbars_cooldown--;
    }

    const bool jailbars_here = (jailbars_mode == MODEL_JAILBARS_MODE_ALWAYS) || (jailbars_mode == MODEL_JAILBARS_MODE_SCREEN && t->floating_bus_address != NO_FLOATING_BUS_ADDRESS);
    if (jailbars_requested && !jailbars_cooldown && jailbars_here && ptr < screen_buffer_ptr + ULA_FRAME_SIZE)
    {
        ptr[0] &= JAILBARS_LEFT_MASK;
        ptr[1] &= JAILBARS_RIGHT_MASK;
        jailbars_requested = false;
        jailbars_cooldown = t->contended_tacts;
    }
}

static void build_tact_info(void)
{
    tact_info = calloc(tacts_per_frame * sizeof(TactInfo), 1);

    const int tacts_per_line = Model_current->tacts_per_line;
    const int first_screen_byte = Model_current->tacts_to_first_screen_byte;

    for (int tact = 0; tact < tacts_per_frame; tact++)
    {
        tact_info[tact].kind = TACT_KIND_NONE;
        tact_info[tact].contended_tacts = 0;
        tact_info[tact].floating_bus_address = NO_FLOATING_BUS_ADDRESS;

        // Two pixels per T-state
        const int x_tact = tact + (ULA_FRAME_BORDER >> 1) - first_screen_byte % tacts_per_line;
        if (x_tact < 0)
        {
            continue;
        }

        const int x = (x_tact % tacts_per_line) << 1;
        const int y = x_tact / tacts_per_line - first_screen_byte / tacts_per_line + ULA_FRAME_BORDER;

        if (x >= ULA_FRAME_WIDTH || y < 0 || y >= ULA_FRAME_HEIGHT)
        {
            continue;
        }

        tact_info[tact].screen_buffer_index = y * ULA_FRAME_WIDTH + x;
        const int pix_index = (tact - first_byte_pixel_tact_index) % 4;

        if (x >= ULA_FRAME_BORDER && x < ULA_FRAME_WIDTH - ULA_FRAME_BORDER && y >= ULA_FRAME_BORDER && y < ULA_FRAME_HEIGHT - ULA_FRAME_BORDER)
        {
            if (pix_index == 0)
            {
                const int scr_x = x - ULA_FRAME_BORDER;
                const int scr_y = y - ULA_FRAME_BORDER;
                tact_info[tact].pixel_addr = (uint16_t)(((scr_y & 0xc0) << 5) | ((scr_y & 0x07) << 8) | ((scr_y & 0x38) << 2) | (scr_x >> 3));
                tact_info[tact].attr_addr = (uint16_t)((SCREEN_ATTRIBUTES + ((scr_y & ~0x07) << 2)) | (scr_x >> 3));
                tact_info[tact].kind = TACT_KIND_SCREEN;
            }
        }
        else if (Model_current->hires_border)
        {
            tact_info[tact].kind = TACT_KIND_HIRES_BORDER;
        }
        else if (pix_index == 0)
        {
            tact_info[tact].kind = TACT_KIND_BORDER;
        }
    }

    contention_start = INT_MAX;
    contention_end = INT_MAX;
    if (Model_current->contended_memory)
    {
        contention_start = first_screen_byte - CONTENTION_START_OFFSET;
        contention_end = contention_start + SCREEN_LINES * tacts_per_line;

        int index = 0;
        int tact = first_screen_byte - CONTENTION_START_OFFSET;
        while (tact < first_screen_byte - CONTENTION_START_OFFSET + SCREEN_LINES * tacts_per_line)
        {
            tact_info[tact++].contended_tacts = Model_current->contention_pattern[index % 8];

            if (++index == SCREEN_LINE_TACTS)
            {
                index = 0;
                tact += tacts_per_line - SCREEN_LINE_TACTS;
            }
        }
    }

    if (Model_current->floating_bus)
    {
        int tact = first_screen_byte - FLOATING_BUS_START_OFFSET;
        while (tact < first_screen_byte + SCREEN_LINES * tacts_per_line)
        {
            const int scr_y = (tact + (ULA_FRAME_BORDER >> 1) - first_screen_byte) / tacts_per_line;
            int pixel_addr = ((scr_y & 0xc0) << 5) | ((scr_y & 0x07) << 8) | ((scr_y & 0x38) << 2);
            int attr_addr = SCREEN_ATTRIBUTES + ((scr_y & ~0x07) << 2);
            for (int i = 0; i < FLOATING_BUS_GROUPS_PER_LINE; i++)
            {
                tact_info[tact++].floating_bus_address = (int16_t)(pixel_addr++);
                tact_info[tact++].floating_bus_address = (int16_t)(attr_addr++);
                tact_info[tact++].floating_bus_address = (int16_t)(pixel_addr++);
                tact_info[tact++].floating_bus_address = (int16_t)(attr_addr++);
                tact += 4;
            }
            tact += tacts_per_line - SCREEN_LINE_TACTS;
        }
    }
}

static uint32_t grb_to_color(uint8_t grb)
{
    const unsigned g = (grb >> 5) & 0x07;
    const unsigned r = (grb >> 2) & 0x07;
    const unsigned b2 = grb & 0x03;
    const unsigned b = (b2 << 1) | (b2 ? 1u : 0u);
    return 0xff000000u | (ULAPLUS_WIDEN(r) << 16) | (ULAPLUS_WIDEN(g) << 8) | ULAPLUS_WIDEN(b);
}

static void update_border_color(int index)
{
    const uint32_t color = plus_on ? plus_colors[8 + index] : PALETTE[index];

    for (int byte = 0; byte < 0x100; byte++)
    {
        if ((byte & 0x07) == index)
        {
            for (int bit = 0; bit < 8; bit++)
            {
                border_color[byte][bit] = color;
            }
        }
    }
}

static void rebuild_border_colors(void)
{
    for (int color = 0; color < 8; color++)
    {
        update_border_color(color);
    }
}

static void ulaplus_reset(void)
{
    plus_on = false;
    plus_register = 0;

    for (int i = 0; i < ULAPLUS_PALETTE_SIZE; i++)
    {
        plus_palette[i] = ULAPLUS_STANDARD_PALETTE[i];
        plus_colors[i] = grb_to_color(plus_palette[i]);
    }
}

static void build_color_tables(void)
{
    for (int byte_attr = 0; byte_attr < 0x100; byte_attr++)
    {
        const uint32_t ink = PALETTE[(byte_attr & 0x07) | ((byte_attr & 0x40) >> 3)];
        const uint32_t paper = PALETTE[((byte_attr >> 3) & 0x07) | ((byte_attr & 0x40) >> 3)];
        const bool flash = (byte_attr & 0x80) != 0;
        attr_ink[byte_attr] = flash ? paper : ink;
        attr_paper[byte_attr] = flash ? ink : paper;
    }

    for (int color = 0; color < 8; color++)
    {
        update_border_color(color);
    }
}

static inline void contended_tacts(uint16_t addr, int tacts, bool allowed, bool force)
{
    const bool contended = (allowed & Memory_contended_bank[addr >> 14]) | (force & non_mreq_contention);
    tacts += tact_info[ULA_current_tact].contended_tacts & -(int)contended;

    while (tacts--)
    {
        ULA_tact();
    }
}

void ULA_init(void)
{
    tacts_per_frame = Model_current->tacts_per_frame;
    first_byte_pixel_tact_index = Model_current->tacts_to_first_screen_byte % 4;
    jailbars_mode = Model_current->jailbars_mode;
    non_mreq_contention = Model_current->contended_memory && !Model_current->contends_mreq_only;

    ulaplus_reset();
    build_tact_info();
    build_color_tables();

    snow_active_phase = 0;

    ULA_current_tact = 0;
    ULA_tacts = 0;
    ULA_current_frame = 0;
    disable_render_counter = 0;
    ULA_port_data = 0xff;
    ULA_border_snow_tact = NO_BORDER_SNOW_TACT;
    ULA_border_snow_data = 0x00;
}

void ULA_clean_up(void)
{
    free(tact_info);
}

void ULA_tact(void)
{
    Spectrum_tact();

    ULA_tacts++;

    if (++ULA_current_tact == tacts_per_frame)
    {
        end_frame();
    }

    if (!disable_render_counter)
    {
        render_tact();
    }
}

void ULA_memory_tacts(uint16_t addr, int tacts)
{
    contended_tacts(addr, tacts, true, false);
}

void ULA_internal_tacts(uint16_t addr, int tacts)
{
    contended_tacts(addr, tacts, non_mreq_contention, false);
}

void ULA_memory_access_tacts(uint16_t addr, int tacts)
{
    contended_tacts(addr, 1, true, false);

    if (Settings_current.display.jailbars)
    {
        jailbars_requested = true;
    }

    while (tacts--)
    {
        ULA_tact();
    }
}

void ULA_m1_t4_tact(uint16_t addr)
{
    ULA_memory_access_tacts(addr, 2);

    if (Model_current->has_snow && !disable_render_counter && (Z80_registers.i & 0xc0) == 0x40)
    {
        if (tact_info[ULA_current_tact].contended_tacts == 4)
        {
            for (int i = ULA_current_tact - 1; i >= 0; i -= 8)
            {
                if (tact_info[i].attr_addr)
                {
                    snow_pixel_addr = (tact_info[i].pixel_addr & ~SNOW_R_BITS) | (Z80_registers.r & SNOW_R_BITS);
                    snow_attr_addr = (tact_info[i].attr_addr & ~SNOW_R_BITS) | (Z80_registers.r & SNOW_R_BITS);
                    snow_active_phase = 1;
                    break;
                }
            }
        }

        if (tact_info[ULA_current_tact].contended_tacts == 2)
        {
            snow_pixel_addr = tact_info[ULA_current_tact + 1].pixel_addr;
            snow_attr_addr = tact_info[ULA_current_tact + 1].attr_addr;
            snow_active_phase = 2;
        }
    }

    ULA_tact();
}

void ULA_io_pre_tacts(uint16_t addr)
{
    if (ULA_ulaplus_enabled && (addr == ULAPLUS_PORT_REGISTER || addr == ULAPLUS_PORT_DATA))
    {
        addr = 0x00fe;
    }

    contended_tacts(addr, 1, non_mreq_contention, false);
}

void ULA_io_post_tacts(uint16_t addr)
{
    if (!non_mreq_contention)
    {
        ULA_tact();
        ULA_tact();
        return;
    }

    if (ULA_ulaplus_enabled && (addr == ULAPLUS_PORT_REGISTER || addr == ULAPLUS_PORT_DATA))
    {
        addr = 0x00fe;
    }

    if (addr & 0x0001)
    {
        if (Memory_contended_bank[addr >> 14])
        {
            contended_tacts(addr, 1, true, true);
            contended_tacts(addr, 1, true, true);
            contended_tacts(addr, 0, true, true);
        }
        else
        {
            ULA_tact();
            ULA_tact();
        }
    }
    else
    {
        contended_tacts(addr, 2, true, true);
    }
}

// The T-states of bus cycles that start at a position of the frame (less than two frames), contention included, without
// running them. They follow the functions above, for the accelerated tape loops (tape_accel.c)
static inline int get_contended_tacts(int position, uint16_t addr, int tacts, bool allowed, bool force)
{
    const bool contended = (allowed & Memory_contended_bank[addr >> 14]) | (force & non_mreq_contention);
    if (position >= tacts_per_frame)
    {
        position -= tacts_per_frame;
    }
    return tacts + (tact_info[position].contended_tacts & -(int)contended);
}

// T-states from a position of the frame to the next one that can be contended
int ULA_get_uncontended_tacts(int position)
{
    if (position < contention_start)
    {
        return contention_start - position;
    }

    if (position >= contention_end)
    {
        return tacts_per_frame - position + contention_start;
    }

    return 0;
}

// A memory cycle (allowed by MREQ) or an internal cycle with the address on the bus
int ULA_get_cycle_tacts(int position, uint16_t addr, int tacts, bool mreq)
{
    return get_contended_tacts(position, addr, tacts, mreq || non_mreq_contention, false);
}

// IO_read of a port that isn't ULAplus'
int ULA_get_io_read_tacts(int position, uint16_t addr)
{
    int tacts = get_contended_tacts(position, addr, 1, non_mreq_contention, false);

    if (!non_mreq_contention)
    {
        tacts += 2;
    }
    else if (addr & 0x0001)
    {
        if (Memory_contended_bank[addr >> 14])
        {
            tacts += get_contended_tacts(position + tacts, addr, 1, true, true);
            tacts += get_contended_tacts(position + tacts, addr, 1, true, true);
            tacts += get_contended_tacts(position + tacts, addr, 0, true, true);
        }
        else
        {
            tacts += 2;
        }
    }
    else
    {
        tacts += get_contended_tacts(position + tacts, addr, 2, true, true);
    }

    return tacts + 1;
}

uint8_t ULA_io_read(uint16_t addr)
{
    uint8_t data = PORT_FE_UNUSED_BITS | PORT_FE_KEY_BITS | (Tape_player_get_signal(true) ? PORT_FE_EAR : 0);

    Tape_player_detect_loader();

    const uint8_t addr_hi = (uint8_t)(addr >> 8);
    for (int row = 0; row < KEYBOARD_ROWS; row++)
    {
        if (!(addr_hi & (1 << row)))
        {
            data &= (uint8_t)~keyboard_rows[row];
        }
    }

    return data;
}

uint8_t ULA_read_bus(void)
{
    if (!Model_current->floating_bus || tact_info[ULA_current_tact].floating_bus_address == NO_FLOATING_BUS_ADDRESS)
    {
        return 0xff;
    }

    return Memory_screen[tact_info[ULA_current_tact].floating_bus_address];
}

void ULA_port_write(uint8_t data)
{
    ULA_port_data = data;
}

void ULA_ulaplus_register_write(uint8_t value)
{
    plus_register = value;
}

void ULA_ulaplus_data_write(uint8_t value)
{
    const uint8_t group = plus_register & ULAPLUS_GROUP_MASK;

    if (group == ULAPLUS_GROUP_PALETTE)
    {
        const uint8_t sub = plus_register & ULAPLUS_SUBGROUP_MASK;
        plus_palette[sub] = value;
        plus_colors[sub] = grb_to_color(value);
    
        if (plus_on && sub >= 8 && sub < 16)
        {
            update_border_color(sub - 8);
        }

        return;
    }

    if (group == ULAPLUS_GROUP_MODE)
    {
        const bool on = (value & ULAPLUS_MODE_PALETTE_ON);

        if (on != plus_on)
        {
            plus_on = on;
            rebuild_border_colors();
        }

        return;
    }
}

uint8_t ULA_ulaplus_data_read(void)
{
    if (plus_register & ULAPLUS_GROUP_MASK)
    {
        return 0x00;
    }

    return plus_palette[plus_register & ULAPLUS_SUBGROUP_MASK];
}

void ULA_set_current_tact(int tact)
{
    ULA_current_tact = tact;
}

void ULA_set_keyboard_rows(const uint8_t* rows)
{
    for (int row = 0; row < KEYBOARD_ROWS; row++)
    {
        keyboard_rows[row] = rows[row];
    }
}

void ULA_update_render_skipping(bool throttle)
{
    if (!throttle)
    {
        disable_render_counter = 0;
        return;
    }

    if (disable_render_counter)
    {
        disable_render_counter--;
    }
    else
    {
        disable_render_counter = THROTTLE_SKIPPED_RENDER_FRAMES;
    }
}
