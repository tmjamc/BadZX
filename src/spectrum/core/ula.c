#include "ula.h"

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "models.h"
#include "memory.h"
#include "spectrum.h"
#include "z80.h"
#include "settings.h"
#include "tape_player.h"

#ifdef __AVX2__
#include <immintrin.h>
#endif

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define THROTTLE_SKIPPED_RENDER_FRAMES  10

#define SCREEN_LINES                    192
#define SCREEN_LINE_TACTS               128
#define SCREEN_ATTRIBUTES               0x1800

#define FLASH_FRAME_BIT                 0x10
#define DEVICES_PERIOD_MASK             0x1f // The slowest one, the AY, runs every 32 T-states

#define SNOW_R_BITS                     0x7f

#define PORT_FE_UNUSED_BITS             0xa0
#define PORT_FE_KEY_BITS                0x1f
#define PORT_FE_EAR                     0x40
#define PORT_FE_SPEAKER                 0x10
#define KEYBOARD_ROWS                   8

// The fade of the EAR input after the speaker bit goes from 1 to 0, as its capacitors discharge. Fitted to the photos of Woodmass's Speaker 2 EAR
// Test on a real 48K Issue 6A: after 37 T-states of speaker it already has the shortest one, and a long one fades in 630 T-states
#define EAR_CHARGE_TACTS                500.0   // Time constants
#define EAR_DISCHARGE_TACTS             1250.0
#define EAR_THRESHOLD                   0.604   // The input is 1 over this part of the full charge
#define EAR_SHORTEST_FADE_TACTS         60      // Between 12 and 112 in the photos
#define EAR_SETTLED_TACTS               100000  // Nothing changes after them
#define SPACE_KEY_ROW                   7
#define SPACE_KEY_BIT                   0x01

#define NO_FLOATING_BUS_ADDRESS         -1

#define BORDER_CELL_TACTS               4
#define NO_SCREEN_BUFFER_INDEX          -1
#define ROM_ADDRESS_MASK                0xc000  // Zero for the addresses of the ROM, 0x0000-0x3fff
#define NO_BORDER_SNOW_TACT             (-BORDER_CELL_TACTS)

#define ULAPLUS_GROUP_MASK              0xc0
#define ULAPLUS_GROUP_PALETTE           0x00
#define ULAPLUS_GROUP_MODE              0x40
#define ULAPLUS_SUBGROUP_MASK           0x3f
#define ULAPLUS_MODE_PALETTE_ON         0x01

#define CONTENTION_START_OFFSET         5
#define FLOATING_BUS_START_OFFSET       2
#define GATE_ARRAY_BUS_START_OFFSET     -1      // The gate array (+2A, +3) reads its first byte 1 T-state after the ULA's position (Float+3)
#define GATE_ARRAY_BUS_BIT              0x01    // The byte read by the CPU from the gate array's bus has bit 0 set
#define FLOATING_BUS_GROUPS_PER_LINE    16

// Narrower ink pixels: the ULA selects the ink of a pixel at once, but the paper 8 ns late, and a pixel lasts 143 ns. Over 256
#define LATE_PAPER_WEIGHT               14

#define ATTR_COLORS_MASK                0x3f    // The ink and the paper of an attribute. 0 if both are black

#define ULAPLUS_WIDEN(x) ((((x) << 5) | ((x) << 2) | ((x) >> 1)) & 0xffu)

enum
{
    TACT_KIND_NONE         = 0,
    TACT_KIND_SCREEN       = 1,
    TACT_KIND_BORDER       = 2,
    TACT_KIND_HIRES_BORDER = 3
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

static uint32_t screen_buffer[3][ULA_FRAME_SIZE]; // The frame being drawn, and the last two

const uint32_t* ULA_frame = screen_buffer[2];
const uint32_t* ULA_previous_frame = screen_buffer[1];
int ULA_frame_number = 0;
int ULA_previous_frame_number = 0;
const uint8_t* ULA_bus_noise = NULL;
int ULA_current_tact = 0;
int64_t ULA_tacts = 0;
int64_t ULA_contended_tacts = 0;
int ULA_current_frame = 0;
uint8_t ULA_port_data = 0xff;
int64_t ULA_border_snow_tact = NO_BORDER_SNOW_TACT;
uint8_t ULA_border_snow_data = 0x00;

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

static const uint8_t ULAPLUS_STANDARD_PALETTE[ULA_PLUS_PALETTE_SIZE] =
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

static int tacts_per_frame;
static int first_byte_pixel_tact_index;
static int screen_buffer_index = 0;
static uint32_t* screen_buffer_ptr = screen_buffer[0];
static TactInfo* tact_info;
static int* draw_tacts;                 // The T-states of the frame that draw something, in order
static int draw_tact_count;
static int next_draw;                   // Index in draw_tacts of the first one not drawn yet in this frame
static int first_draw;                  // And of the first one drawn: not 0 if the clock was moved, or if the frame wasn't being drawn
static uint32_t attr_ink[0x100];
static uint32_t attr_paper[0x100];
static uint32_t border_color[0x100][0x08];
static uint32_t attr_ink_edge[0x100];   // The colours of a pixel set after one that isn't, and the opposite, with the narrower ink pixels
static uint32_t attr_paper_edge[0x100];
static uint32_t border_edge[0x08];
static int disable_render_counter = 0;
static int frames_to_drawn = 0;        // With run-ahead, the ones that end before the one that is drawn
static bool non_mreq_contention;
static bool even_m1;
static int snow_pixel_addr;
static int snow_attr_addr;
static int snow_active_phase = 0;
static uint8_t keyboard_rows[KEYBOARD_ROWS];
static uint8_t bus_noise_buffer[2][ULA_BUS_NOISE_SIZE];
static int bus_noise_buffer_index = 0;
static bool bus_noise_on;              // The bus noise of this frame is being stored: on, and the frame is drawn

static bool plus_mode;                  // The program has turned the palette of ULAplus on
static bool plus_on;                    // It's shown: plus_mode, if ULAplus is enabled in the settings
static uint8_t flash_mask;              // 0xff on the frames where flash inverts the cells, 0x7f on the others. Set once per frame
static bool flash_bug;                  // The model has it and it isn't turned off. Set once per frame
static bool narrow_ink;                 // The same for the narrower ink pixels
static uint8_t last_cell_attr;          // The last screen cell drawn: its attribute (without the flash bit if flash didn't invert it)
static uint8_t last_cell_ink_pixels;    // and its pixels drawn with the ink, after the flash. 0 after a border cell, which is all paper
static uint8_t plus_register;
static uint8_t plus_palette[ULA_PLUS_PALETTE_SIZE];
static uint32_t plus_colors[ULA_PLUS_PALETTE_SIZE];

static double ear_charge;               // The charge of the EAR input when the speaker bit changed last, from 0 to 1
static int64_t speaker_change_tacts;    // ULA_tacts then
static int ear_fade_tacts;              // How long the input stays at 1 since then, when the bit went to 0

static void render_up_to(int last_tact);
static void rebuild_border_colors(void);
static void skip_drawn_tacts(void);

#pragma region Drawing the cells
// Two versions of the functions that work on many pixels at once: with AVX2, and in plain C for the processors without it (ARM).
// Both give the same pixels
#ifdef __AVX2__

static inline void draw_cell_pixels(uint32_t* ptr, uint8_t pixels, uint32_t ink, uint32_t paper)
{
    const __m256i bits = _mm256_setr_epi32(0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01);
    const __m256i is_ink = _mm256_cmpeq_epi32(_mm256_and_si256(_mm256_set1_epi32(pixels), bits), bits);
    const __m256i colors = _mm256_blendv_epi8(_mm256_set1_epi32((int)paper), _mm256_set1_epi32((int)ink), is_ink);
    _mm256_storeu_si256((__m256i*)ptr, colors);
}

// Draws again only the pixels of the mask
static inline void draw_cell_edges(uint32_t* ptr, uint8_t pixels, uint8_t mask, uint32_t ink, uint32_t paper)
{
    const __m256i bits = _mm256_setr_epi32(0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01);
    const __m256i is_ink = _mm256_cmpeq_epi32(_mm256_and_si256(_mm256_set1_epi32(pixels), bits), bits);
    const __m256i is_edge = _mm256_cmpeq_epi32(_mm256_and_si256(_mm256_set1_epi32(mask), bits), bits);
    const __m256i colors = _mm256_blendv_epi8(_mm256_set1_epi32((int)paper), _mm256_set1_epi32((int)ink), is_ink);
    _mm256_maskstore_epi32((int*)ptr, is_edge, colors);
}

#else

static inline void draw_cell_pixels(uint32_t* ptr, uint8_t pixels, uint32_t ink, uint32_t paper)
{
    for (int i = 0; i < 8; i++)
    {
        ptr[i] = (pixels & (0x80 >> i)) ? ink : paper;
    }
}

// Draws again only the pixels of the mask
static inline void draw_cell_edges(uint32_t* ptr, uint8_t pixels, uint8_t mask, uint32_t ink, uint32_t paper)
{
    for (int i = 0; i < 8; i++)
    {
        if (mask & (0x80 >> i))
        {
            ptr[i] = (pixels & (0x80 >> i)) ? ink : paper;
        }
    }
}

#endif

static void update_plus_on(void)
{
    const bool on = plus_mode && Settings_current.display.ulaplus;

    if (on != plus_on)
    {
        plus_on = on;
        rebuild_border_colors();
    }
}

static inline void set_flash_mask(void)
{
    flash_mask = (ULA_current_frame & FLASH_FRAME_BIT) ? 0xff : 0x7f;
}

static void update_quirks(void)
{
    flash_bug = Model_current->has_flash_bug && Settings_current.quirks.flash_bug;
    narrow_ink = Model_current->has_narrow_ink && Settings_current.quirks.narrow_ink;
}

static inline void end_frame(void)
{
    render_up_to(tacts_per_frame - 1);
    next_draw = 0;
    first_draw = 0;

    ULA_current_tact = 0;
    ULA_current_frame++;

    if (bus_noise_on)
    {
        ULA_bus_noise = bus_noise_buffer[bus_noise_buffer_index];
        bus_noise_buffer_index = 1 - bus_noise_buffer_index;
        memset(bus_noise_buffer[bus_noise_buffer_index], 0, ULA_BUS_NOISE_SIZE);
    }
    set_flash_mask();
    update_quirks();
    update_plus_on(); // The setting may have changed

    // A frame that wasn't drawn isn't shown: the next one uses its buffer
    if (!disable_render_counter)
    {
        ULA_previous_frame = ULA_frame;
        ULA_previous_frame_number = ULA_frame_number;
        ULA_frame = screen_buffer_ptr;
        ULA_frame_number = ULA_current_frame;

        screen_buffer_index = (screen_buffer_index + 1) % 3;
        screen_buffer_ptr = screen_buffer[screen_buffer_index];
    }

    if (frames_to_drawn > 0 && --frames_to_drawn == 0)
    {
        disable_render_counter = 0;
        ULA_start_bus_noise();
    }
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
        attr &= flash_mask;
        *ink = attr_ink[attr];
        *paper = attr_paper[attr];
    }
}

// Narrower ink pixels: where the pixels change between ink and paper, for 8 ns the ULA has both or none selected, and its output is
// the paper (from paper to ink) or 1 in the three colours (from ink to paper), whatever the colours are. So a bright paper is wider and a
// dark ink narrower, and a bright ink on a dark paper is only moved. The frame has one dot for each pixel, so the first one after each
// change takes that part of the other colour. Explained by Chris Smith in
// https://worldofspectrum.org/forums/discussion/22690/interlace-demo/p2 (his tables, which match real machines; his formula doesn't).
// Returns the pixels that follow a change
static inline uint8_t ink_edges(uint8_t ink_pixels)
{
    return ink_pixels ^ (uint8_t)((ink_pixels >> 1) | (last_cell_ink_pixels << 7));
}
#pragma endregion

#pragma region Catch-up
// cell_addr is the pixel address of the cell in the frame (its column), pixel_addr and attr_addr what the ULA reads (snow changes them)
static inline void render_screen_cell(uint32_t* ptr, uint16_t cell_addr, uint16_t pixel_addr, uint16_t attr_addr)
{
    const uint8_t* screen = Memory_screen;
    const uint8_t pixels = screen[pixel_addr];
    const uint8_t attr = screen[attr_addr] & flash_mask;
    const uint8_t ink_pixels = (attr & 0x80) ? (uint8_t)~pixels : pixels; // Flash inverts the pixels, not the colours
    uint32_t ink, paper;
    attribute_colors(screen[attr_addr], &ink, &paper);

    draw_cell_pixels(ptr, pixels, ink, paper);

    // Flash bug (https://sinclair.wiki.zxnet.co.uk/wiki/ZX_Spectrum_ULA): the flash signal is not in sync with the pixels, so where the
    // flash of two cells differs, the last pixel of the first one takes the flash of the second, but only where the bit changes between
    // that pixel and the first pixel of the second cell (the flashing cursor, with paper on both sides of its edges, isn't affected).
    // Fixed here when the second cell is drawn, by inverting the last pixel of the first one. Not in column 0, after the border; after
    // column 31 comes the border, which never flashes. Only on the frames where flash inverts the cells
    if ((flash_mask & 0x80) && flash_bug && !plus_on)
    {
        // The bit of the last pixel differs from the one of the first pixel of this cell, and so does the flash: after the flash they are equal
        if ((cell_addr & 0x1f) && ((attr ^ last_cell_attr) & 0x80) && ((ink_pixels >> 7) & 0x01) == (last_cell_ink_pixels & 0x01))
        {
            last_cell_ink_pixels ^= 0x01;

            const bool is_edge = narrow_ink && ((last_cell_ink_pixels ^ (last_cell_ink_pixels >> 1)) & 0x01);
            const uint32_t* inks = is_edge ? attr_ink_edge : attr_ink;
            const uint32_t* papers = is_edge ? attr_paper_edge : attr_paper;
            const bool is_set = ((last_cell_ink_pixels ^ (last_cell_attr >> 7)) & 0x01) != 0;
            ptr[-1] = is_set ? inks[last_cell_attr] : papers[last_cell_attr];
        }
    }

    if (narrow_ink && !plus_on)
    {
        const uint8_t edges = ink_edges(ink_pixels);
        if (edges)
        {
            draw_cell_edges(ptr, pixels, edges, attr_ink_edge[attr], attr_paper_edge[attr]);
        }
    }

    last_cell_attr = attr;
    last_cell_ink_pixels = ink_pixels;
}

// Draws the cell (or the 2 pixels of a hires border) of a T-state, with the state of the ULA and the memory at the moment the drawing
// catches up with it: nothing that changes the picture has happened since that T-state
static inline void render_draw_tact(int tact, int64_t frame_start_tacts)
{
    const TactInfo* t = &tact_info[tact];
    uint32_t* ptr = screen_buffer_ptr + t->screen_buffer_index;

    if (t->kind == TACT_KIND_SCREEN)
    {
        if (snow_active_phase != 1)
        {
            render_screen_cell(ptr, t->pixel_addr, t->pixel_addr, t->attr_addr);
        }
        else
        {
            render_screen_cell(ptr, t->pixel_addr, (uint16_t)snow_pixel_addr, (uint16_t)snow_attr_addr);
        }

        if (snow_active_phase)
        {
            snow_active_phase--;
        }
    }
    else
    {
        const uint32_t* border = border_color[ULA_port_data];
        memcpy(ptr, border, t->kind == TACT_KIND_BORDER ? 32 : 8);

        // The border on the right of a cell that ends with ink
        if (narrow_ink && !plus_on && (last_cell_ink_pixels & 0x01) && (last_cell_attr & ATTR_COLORS_MASK))
        {
            ptr[0] = border_edge[ULA_port_data & 0x07];
        }
        last_cell_ink_pixels = 0x00;

        // Inves border snow: the data written to the port is visible for a moment, before it's combined with the RAM.
        // Only in the cell that follows the write, so the writes outside the visible border don't leave any dot
        if (t->kind == TACT_KIND_BORDER && frame_start_tacts + tact - ULA_border_snow_tact <= BORDER_CELL_TACTS)
        {
            memcpy(ptr, border_color[ULA_border_snow_data], 8);
        }
    }
}

// Catch-up rendering: the frame is drawn up to a T-state (included) only before something changes the picture (a write to the
// screen or to the ULA port, the paging of the screen, ULAplus, snow) and at the end of the frame, not at every T-state.
// On the frames that aren't drawn the T-states are skipped
static void render_up_to(int last_tact)
{
    if (disable_render_counter)
    {
        while (next_draw < draw_tact_count && draw_tacts[next_draw] <= last_tact)
        {
            next_draw++;
        }

        first_draw = next_draw;
        return;
    }

    const int64_t frame_start_tacts = ULA_tacts - ULA_current_tact;
    while (next_draw < draw_tact_count && draw_tacts[next_draw] <= last_tact)
    {
        render_draw_tact(draw_tacts[next_draw++], frame_start_tacts);
    }
}

// After the clock moves to a T-state without drawing (reset, snapshot), the T-states up to it stay as they are
static void skip_drawn_tacts(void)
{
    next_draw = 0;
    while (next_draw < draw_tact_count && draw_tacts[next_draw] <= ULA_current_tact)
    {
        next_draw++;
    }
    first_draw = next_draw;
}

// Two pixels per T-state. The result can be outside the frame
static void get_tact_position(int tact, int* x, int* y)
{
    const int tacts_per_line = Model_current->tacts_per_line;
    const int first_screen_byte = Model_current->tacts_to_first_screen_byte;

    // One line more, so it's never negative
    const int x_tact = tact + (ULA_FRAME_BORDER >> 1) - first_screen_byte % tacts_per_line + tacts_per_line;
    *x = (x_tact % tacts_per_line) << 1;
    *y = x_tact / tacts_per_line - 1 - first_screen_byte / tacts_per_line + ULA_FRAME_BORDER;
}

void ULA_render_catch_up(void)
{
    render_up_to(ULA_current_tact);
}

bool ULA_get_beam_position(int* x, int* y)
{
    get_tact_position(ULA_current_tact, x, y);
    return *x < ULA_FRAME_WIDTH && *y >= 0 && *y < ULA_FRAME_HEIGHT;
}

void ULA_get_frame_in_progress(uint32_t* frame, uint32_t* previous_frame)
{
    ULA_render_catch_up();
    memcpy(frame, ULA_frame, sizeof(screen_buffer[0]));
    memcpy(previous_frame, ULA_previous_frame, sizeof(screen_buffer[0]));

    for (int i = first_draw; i < next_draw; i++)
    {
        const TactInfo* t = &tact_info[draw_tacts[i]];
        const size_t size = (t->kind == TACT_KIND_HIRES_BORDER ? 2 : 8) * sizeof(uint32_t);
        memcpy(frame + t->screen_buffer_index, screen_buffer_ptr + t->screen_buffer_index, size);
        memcpy(previous_frame + t->screen_buffer_index, ULA_frame + t->screen_buffer_index, size);
    }
}
#pragma endregion

#pragma region Table of the T-states
// What each T-state draws, and where. The other fields get their default value
static void set_tact_drawing(void)
{
    for (int tact = 0; tact < tacts_per_frame; tact++)
    {
        tact_info[tact].kind = TACT_KIND_NONE;
        tact_info[tact].contended_tacts = 0;
        tact_info[tact].floating_bus_address = NO_FLOATING_BUS_ADDRESS;
        tact_info[tact].screen_buffer_index = NO_SCREEN_BUFFER_INDEX;

        int x;
        int y;
        get_tact_position(tact, &x, &y);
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
}

static void set_tact_contention(void)
{
    const int tacts_per_line = Model_current->tacts_per_line;
    const int first_screen_byte = Model_current->tacts_to_first_screen_byte;

    int index = 0;
    int tact = first_screen_byte - CONTENTION_START_OFFSET;
    while (tact < first_screen_byte - CONTENTION_START_OFFSET + SCREEN_LINES * tacts_per_line)
    {
        tact_info[tact++].contended_tacts = Model_current->contention_pattern[index % 8];

        if (++index == Model_current->contention_line_tacts)
        {
            index = 0;
            tact += tacts_per_line - Model_current->contention_line_tacts;
        }
    }
}

// Fills the T-states without a fetch with the address of the last one
static void hold_floating_bus(void)
{
    // Before the first fetch of the frame the bus still holds the last one of the previous frame
    int16_t last = NO_FLOATING_BUS_ADDRESS;
    for (int tact = 0; tact < tacts_per_frame; tact++)
    {
        if (tact_info[tact].floating_bus_address != NO_FLOATING_BUS_ADDRESS)
        {
            last = tact_info[tact].floating_bus_address;
        }
    }
    for (int tact = 0; tact < tacts_per_frame; tact++)
    {
        if (tact_info[tact].floating_bus_address == NO_FLOATING_BUS_ADDRESS)
        {
            tact_info[tact].floating_bus_address = last;
        }
        last = tact_info[tact].floating_bus_address;
    }
}

// The gate array (+2A, +3) keeps the last byte it read on the bus, so every T-state gets the address of the last fetch.
// In the T-state after the last fetch of a line (its 129th contended one) it starts another, of the next pixel byte, which
// only shows during that T-state (Hikaru's +2A/+3 test on Spectramine, 0x01 at 14496).
static void set_tact_floating_bus(void)
{
    const int tacts_per_line = Model_current->tacts_per_line;
    const int first_screen_byte = Model_current->tacts_to_first_screen_byte;
    const bool gate_array = Model_current->has_gate_array;
    int extra_fetch_tacts[SCREEN_LINES];
    int16_t extra_fetch_addresses[SCREEN_LINES];
    int line = 0;

    int tact = first_screen_byte - (gate_array ? GATE_ARRAY_BUS_START_OFFSET : FLOATING_BUS_START_OFFSET);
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
        if (line < SCREEN_LINES)
        {
            extra_fetch_tacts[line] = tact;
            extra_fetch_addresses[line++] = (int16_t)pixel_addr;
        }
        tact += tacts_per_line - SCREEN_LINE_TACTS;
    }

    if (gate_array)
    {
        hold_floating_bus();
        for (int i = 0; i < line; i++)
        {
            tact_info[extra_fetch_tacts[i]].floating_bus_address = extra_fetch_addresses[i];
        }
    }
}

static void list_draw_tacts(void)
{
    draw_tact_count = 0;
    for (int tact = 0; tact < tacts_per_frame; tact++)
    {
        draw_tact_count += tact_info[tact].kind != TACT_KIND_NONE;
    }

    draw_tacts = malloc(draw_tact_count * sizeof(int));
    int count = 0;
    for (int tact = 0; tact < tacts_per_frame; tact++)
    {
        if (tact_info[tact].kind != TACT_KIND_NONE)
        {
            draw_tacts[count++] = tact;
        }
    }
}

static void build_tact_info(void)
{
    tact_info = calloc(tacts_per_frame * sizeof(TactInfo), 1);

    set_tact_drawing();

    if (Model_current->contended_memory)
    {
        set_tact_contention();
    }

    if (Model_current->floating_bus || Model_current->has_gate_array)
    {
        set_tact_floating_bus();
    }

    list_draw_tacts();
}
#pragma endregion

#pragma region Colours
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
    plus_mode = false;
    plus_on = false;
    plus_register = 0;

    for (int i = 0; i < ULA_PLUS_PALETTE_SIZE; i++)
    {
        plus_palette[i] = ULAPLUS_STANDARD_PALETTE[i];
        plus_colors[i] = grb_to_color(plus_palette[i]);
    }
}

// A pixel whose first 8 ns have another colour
static uint32_t mix_late_color(uint32_t color, uint32_t late_color)
{
    uint32_t mixed = 0xff000000u;

    for (int shift = 0; shift < 24; shift += 8)
    {
        const uint32_t channel = (color >> shift) & 0xff;
        const uint32_t late_channel = (late_color >> shift) & 0xff;
        mixed |= ((channel * (256 - LATE_PAPER_WEIGHT) + late_channel * LATE_PAPER_WEIGHT + 128) >> 8) << shift;
    }

    return mixed;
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

        const uint32_t ink_edge = mix_late_color(ink, paper);
        // Not with both black: on a real machine it can hardly be seen, but here it would show what a program hides that way
        const uint32_t paper_edge = (byte_attr & ATTR_COLORS_MASK) ? mix_late_color(paper, PALETTE[(byte_attr & 0x40) ? 15 : 7]) : paper;
        attr_ink_edge[byte_attr] = flash ? paper_edge : ink_edge;
        attr_paper_edge[byte_attr] = flash ? ink_edge : paper_edge;
    }

    for (int color = 0; color < 8; color++)
    {
        update_border_color(color);
        border_edge[color] = mix_late_color(PALETTE[color], PALETTE[7]);
    }
}
#pragma endregion

#pragma region Clock
// Advances the clock. Before each T-state whose count is a multiple of 16 the devices run; then the T-states are counted, and the frame
// ends after its last one. Done in runs up to the next device tick; the drawing catches up later (render_up_to)
static inline void advance(int tacts)
{
    while (tacts > 0)
    {
        if (!(ULA_tacts & SPECTRUM_DEVICE_TACT_MASK))
        {
            Spectrum_tact();
        }

        int run = SPECTRUM_DEVICE_TACT_MASK + 1 - (int)(ULA_tacts & SPECTRUM_DEVICE_TACT_MASK);
        if (run > tacts)
        {
            run = tacts;
        }

        tacts -= run;
        ULA_tacts += run;
        ULA_current_tact += run;

        if (ULA_current_tact >= tacts_per_frame)
        {
            const int next_frame_tact = ULA_current_tact - tacts_per_frame;
            end_frame();
            ULA_current_tact = next_frame_tact;
        }
    }
}

static inline void contended_tacts(uint16_t addr, int tacts, bool allowed, bool force)
{
    const bool contended = (allowed & Memory_contended_bank[addr >> 14]) | (force & non_mreq_contention);
    const int wait = tact_info[ULA_current_tact].contended_tacts & -(int)contended;

    ULA_contended_tacts += wait;
    advance(wait + tacts);
}
#pragma endregion

#pragma region Start and end
void ULA_init(void)
{
    tacts_per_frame = Model_current->tacts_per_frame;
    first_byte_pixel_tact_index = Model_current->tacts_to_first_screen_byte % 4;
    update_quirks();
    last_cell_attr = 0x00;
    last_cell_ink_pixels = 0x00;
    even_m1 = Model_current->even_m1;
    non_mreq_contention = Model_current->contended_memory && !Model_current->contends_mreq_only;

    ulaplus_reset();
    build_tact_info();
    build_color_tables();

    snow_active_phase = 0;

    ULA_current_tact = 0;
    ULA_tacts = 0;
    ULA_current_frame = 0;
    flash_mask = 0x7f;
    disable_render_counter = 0;
    frames_to_drawn = 0;
    ULA_port_data = 0xff;
    ear_charge = 0.0;
    speaker_change_tacts = 0;
    ULA_border_snow_tact = NO_BORDER_SNOW_TACT;
    ULA_border_snow_data = 0x00;
    ULA_bus_noise = NULL;
    bus_noise_on = false;
    skip_drawn_tacts();
}

void ULA_clean_up(void)
{
    free(tact_info);
    free(draw_tacts);
    tact_info = NULL;
    draw_tacts = NULL;
    draw_tact_count = 0;
    next_draw = 0;
    first_draw = 0;
}
#pragma endregion

#pragma region T-states of the CPU
// Counts an access outside the ROM at the T-state where it happens, after its contention
static inline void store_bus_noise(uint16_t addr)
{
    const int tact = ULA_current_tact + (tact_info[ULA_current_tact].contended_tacts & -(int)Memory_contended_bank[addr >> 14]);
    if (tact < tacts_per_frame)
    {
        const int index = tact_info[tact].screen_buffer_index;
        if (index != NO_SCREEN_BUFFER_INDEX)
        {
            uint8_t* count = &bus_noise_buffer[bus_noise_buffer_index][index >> 1];
            *count = (uint8_t)(*count + (*count < UINT8_MAX));
        }
    }
}

void ULA_tact(void)
{
    advance(1);
}

void ULA_memory_tacts(uint16_t addr, int tacts)
{
    contended_tacts(addr, tacts, true, false);
}

// T-states without MREQ: each one is contended on its own, on the models that contend them
void ULA_internal_tacts(uint16_t addr, int tacts)
{
    if (!non_mreq_contention || !Memory_contended_bank[addr >> 14])
    {
        advance(tacts);
        return;
    }

    while (tacts--)
    {
        contended_tacts(addr, 1, true, false);
    }
}

void ULA_memory_access_tacts(uint16_t addr, int tacts)
{
    if (bus_noise_on && (addr & ROM_ADDRESS_MASK))
    {
        store_bus_noise(addr);
    }

    // The contention of the first T-state, then the rest of the cycle
    contended_tacts(addr, 1 + tacts, true, false);
}

void ULA_m1_t4_tact(uint16_t addr)
{
    // The opcode after a prefix doesn't come here, but it always starts at an even T-state: the prefix takes 4
    if (even_m1 && (ULA_current_tact & 1))
    {
        ++ULA_contended_tacts;
        advance(1);
    }

    ULA_memory_access_tacts(addr, 2);

    // Snow when the refresh address (I) points to contended memory: 0x40-0x7f, or on the 128K also 0xc0-0xff with bank 1, 3, 5 or 7 paged
    if (Model_current->has_snow && !disable_render_counter && Memory_contended_bank[Z80_registers.i >> 6] && Settings_current.quirks.snow)
    {
        ULA_render_catch_up();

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

    advance(1);
}
#pragma endregion

#pragma region Ports and floating bus
static int get_speaker_tacts(void)
{
    return (int)min(ULA_tacts - speaker_change_tacts, EAR_SETTLED_TACTS);
}

static double get_ear_charge(void)
{
    return (ULA_port_data & PORT_FE_SPEAKER) != 0
        ? 1.0 - (1.0 - ear_charge) * exp(-get_speaker_tacts() / EAR_CHARGE_TACTS)
        : ear_charge * exp(-get_speaker_tacts() / EAR_DISCHARGE_TACTS);
}

// After the speaker bit changes. It only matters when it goes to 0
static void update_ear_fade(void)
{
    const int tacts = ear_charge > EAR_THRESHOLD ? (int)(EAR_DISCHARGE_TACTS * log(ear_charge / EAR_THRESHOLD)) : 0;
    ear_fade_tacts = max(tacts, EAR_SHORTEST_FADE_TACTS);
}

static inline bool is_ear_fading(void)
{
    return Model_current->has_ear_fade && Settings_current.quirks.ear_fade && ULA_tacts - speaker_change_tacts < ear_fade_tacts;
}

void ULA_io_pre_tacts(uint16_t addr)
{
    if (Settings_current.display.ulaplus && (addr == ULAPLUS_PORT_REGISTER || addr == ULAPLUS_PORT_DATA))
    {
        addr = 0x00fe;
    }

    contended_tacts(addr, 1, non_mreq_contention, false);
}

// The ULA takes the data written to its port at the end of the contention, so the border changes after the wait (azesmbog's ULA 128
// Timing Test, a write 4 T-states before the screen). The wait ends on an uncontended T-state, so ULA_io_post_tacts doesn't add it again
void ULA_io_write_wait(uint16_t addr)
{
    if (non_mreq_contention && !(addr & 0x0001))
    {
        contended_tacts(addr, 0, true, true);
    }
}

void ULA_io_post_tacts(uint16_t addr)
{
    if (!non_mreq_contention)
    {
        advance(2);
        return;
    }

    if (Settings_current.display.ulaplus && (addr == ULAPLUS_PORT_REGISTER || addr == ULAPLUS_PORT_DATA))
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
            advance(2);
        }
    }
    else
    {
        contended_tacts(addr, 2, true, true);
    }
}

uint8_t ULA_io_read(uint16_t addr)
{
    // The EAR input also sees the speaker output (bit 4 of the last write, as an Issue 3 48K), except on the +2A and +3 (Fuse, Es.pectrum).
    // Not while the tape plays: its signal drives the input (azesmbog's Non-Standard Tape Test writes bit 4 while it loads)
    const bool speaker = !Model_current->has_gate_array && !Tape_player_is_playing && ((ULA_port_data & PORT_FE_SPEAKER) != 0 || is_ear_fading());
    uint8_t data = PORT_FE_UNUSED_BITS | PORT_FE_KEY_BITS | (Tape_player_get_signal(true) != speaker ? PORT_FE_EAR : 0);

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

// The last byte that the gate array (+2A, +3) read, with bit 0 set (Float+3 on Spectramine)
uint8_t ULA_read_gate_array_bus(void)
{
    return (uint8_t)(Memory_screen[tact_info[ULA_current_tact].floating_bus_address] | GATE_ARRAY_BUS_BIT);
}

void ULA_port_write(uint8_t data)
{
    ULA_render_catch_up();

    const bool speaker_changes = ((data ^ ULA_port_data) & PORT_FE_SPEAKER) != 0;
    if (speaker_changes)
    {
        ear_charge = get_ear_charge();
        speaker_change_tacts = ULA_tacts;
    }

    ULA_port_data = data;

    if (speaker_changes)
    {
        update_ear_fade();
    }
}
#pragma endregion

#pragma region ULAplus
void ULA_ulaplus_register_write(uint8_t value)
{
    plus_register = value;
}

void ULA_ulaplus_data_write(uint8_t value)
{
    ULA_render_catch_up();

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
        plus_mode = (value & ULAPLUS_MODE_PALETTE_ON);
        update_plus_on();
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
#pragma endregion

#pragma region Keyboard, clock and frames
void ULA_set_current_tact(int tact)
{
    ULA_current_tact = tact;
    skip_drawn_tacts();
}

void ULA_advance_tacts(int tacts)
{
    advance(tacts);
}

void ULA_set_keyboard_rows(const uint8_t* rows)
{
    for (int row = 0; row < KEYBOARD_ROWS; row++)
    {
        keyboard_rows[row] = rows[row];
    }
}

bool ULA_is_space_pressed(void)
{
    return (keyboard_rows[SPACE_KEY_ROW] & SPACE_KEY_BIT) != 0;
}

void ULA_update_render_skipping(bool throttle)
{
    ULA_render_catch_up();
    frames_to_drawn = 0;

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

void ULA_draw_only_after(int frames)
{
    disable_render_counter = 1;
    bus_noise_on = false;
    frames_to_drawn = frames;
}

void ULA_draw_screen(const uint8_t* screen, uint32_t* pixels)
{
    for (int y = 0; y < ULA_SCREEN_HEIGHT; y++)
    {
        const uint8_t* line = screen + (((y & 0xc0) << 5) | ((y & 0x07) << 8) | ((y & 0x38) << 2));
        const uint8_t* attributes = screen + 0x1800 + (y >> 3) * 32;

        for (int x = 0; x < ULA_SCREEN_WIDTH; x++)
        {
            const uint8_t attribute = attributes[x >> 3] & 0x7f;
            *pixels++ = (line[x >> 3] & (0x80 >> (x & 7))) != 0 ? attr_ink[attribute] : attr_paper[attribute];
        }
    }
}
#pragma endregion

#pragma region Saved state
void ULA_get_internal_state(ULA_InternalState* state)
{
    state->device_tact = (int)(ULA_tacts & DEVICES_PERIOD_MASK);
    state->current_frame = ULA_current_frame;
    state->snow_active_phase = snow_active_phase;
    state->port_data = ULA_port_data;
    state->ear_charge = ear_charge;
    state->speaker_tacts = get_speaker_tacts();
    state->plus_mode = plus_mode;
    state->plus_register = plus_register;
    memcpy(state->plus_palette, plus_palette, sizeof(plus_palette));
}

void ULA_set_internal_state(const ULA_InternalState* state)
{
    ULA_tacts = state->device_tact;
    ULA_current_frame = state->current_frame;
    set_flash_mask();
    snow_active_phase = state->snow_active_phase;
    ULA_port_data = state->port_data;
    ULA_border_snow_tact = NO_BORDER_SNOW_TACT; // It could be after the clock of the state

    plus_mode = state->plus_mode;
    plus_register = state->plus_register;
    memcpy(plus_palette, state->plus_palette, sizeof(plus_palette));
    for (int i = 0; i < ULA_PLUS_PALETTE_SIZE; i++)
    {
        plus_colors[i] = grb_to_color(plus_palette[i]);
    }
    plus_on = plus_mode && Settings_current.display.ulaplus;
    rebuild_border_colors();

    ear_charge = state->ear_charge;
    speaker_change_tacts = ULA_tacts - state->speaker_tacts;
    update_ear_fade();
}

void ULA_replace_clock(int64_t tacts)
{
    speaker_change_tacts += tacts - ULA_tacts;
    ULA_tacts = tacts;
}

void ULA_get_picture(ULA_Picture* picture)
{
    ULA_render_catch_up();

    memcpy(picture->buffers, screen_buffer, sizeof(screen_buffer));
    memcpy(picture->bus_noise, bus_noise_buffer, sizeof(bus_noise_buffer));
    picture->buffer_index = screen_buffer_index;
    picture->frame_buffer_index = (int)((ULA_frame - screen_buffer[0]) / ULA_FRAME_SIZE);
    picture->previous_frame_buffer_index = (int)((ULA_previous_frame - screen_buffer[0]) / ULA_FRAME_SIZE);
    picture->frame_number = ULA_frame_number;
    picture->previous_frame_number = ULA_previous_frame_number;
    picture->next_draw = next_draw;
    picture->first_draw = first_draw;
    picture->disable_render_counter = disable_render_counter;
    picture->bus_noise_index = bus_noise_buffer_index;
    picture->has_bus_noise = ULA_bus_noise != NULL;
    picture->bus_noise_on = bus_noise_on;
    picture->snow_pixel_addr = snow_pixel_addr;
    picture->snow_attr_addr = snow_attr_addr;
    picture->last_cell_attr = last_cell_attr;
    picture->last_cell_ink_pixels = last_cell_ink_pixels;
    picture->border_snow_tact = ULA_border_snow_tact;
    picture->border_snow_data = ULA_border_snow_data;
}

void ULA_set_picture(const ULA_Picture* picture)
{
    memcpy(screen_buffer, picture->buffers, sizeof(screen_buffer));
    memcpy(bus_noise_buffer, picture->bus_noise, sizeof(bus_noise_buffer));
    screen_buffer_index = picture->buffer_index;
    screen_buffer_ptr = screen_buffer[screen_buffer_index];
    ULA_frame = screen_buffer[picture->frame_buffer_index];
    ULA_previous_frame = screen_buffer[picture->previous_frame_buffer_index];
    ULA_frame_number = picture->frame_number;
    ULA_previous_frame_number = picture->previous_frame_number;
    next_draw = picture->next_draw;
    first_draw = picture->first_draw;
    disable_render_counter = picture->disable_render_counter;
    bus_noise_buffer_index = picture->bus_noise_index;
    ULA_bus_noise = picture->has_bus_noise ? bus_noise_buffer[1 - bus_noise_buffer_index] : NULL;
    bus_noise_on = picture->bus_noise_on;
    snow_pixel_addr = picture->snow_pixel_addr;
    snow_attr_addr = picture->snow_attr_addr;
    last_cell_attr = picture->last_cell_attr;
    last_cell_ink_pixels = picture->last_cell_ink_pixels;
    ULA_border_snow_tact = picture->border_snow_tact;
    ULA_border_snow_data = picture->border_snow_data;
}
#pragma endregion

#pragma region Bus noise
// Called before each frame. The bus noise is only stored for the frames that are drawn: the others keep the last picture and its noise
void ULA_start_bus_noise(void)
{
    if (Settings_current.display.bus_noise == 0 || !Model_current->has_bus_noise)
    {
        ULA_bus_noise = NULL;
        bus_noise_on = false;
        return;
    }

    // The buffer is cleared at the end of each stored frame, or here when storing starts again
    const bool on = !disable_render_counter;
    if (on && !bus_noise_on)
    {
        memset(bus_noise_buffer[bus_noise_buffer_index], 0, ULA_BUS_NOISE_SIZE);
    }
    bus_noise_on = on;
}
#pragma endregion
