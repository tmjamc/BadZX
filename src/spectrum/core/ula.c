#include "ula.h"
#include <immintrin.h>
#include <string.h>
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

#define JAILBAR                         0xff

#define SNOW_R_BITS                     0x7f

#define PORT_FE_UNUSED_BITS             0xa0
#define PORT_FE_KEY_BITS                0x1f
#define PORT_FE_EAR                     0x40
#define PORT_FE_SPEAKER                 0x10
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
#define GATE_ARRAY_BUS_START_OFFSET     -1      // The gate array (+2A, +3) reads its first byte 1 T-state after the ULA's position (Float+3)
#define GATE_ARRAY_BUS_BIT              0x01    // The byte read by the CPU from the gate array's bus has bit 0 set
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
const uint8_t* ULA_jailbars = NULL;
int ULA_current_tact = 0;
int64_t ULA_tacts = 0;
int ULA_current_frame = 0;
uint8_t ULA_port_data = 0xff;
int64_t ULA_border_snow_tact = NO_BORDER_SNOW_TACT;
uint8_t ULA_border_snow_data = 0x00;

// ULAplus is enabled by the first write to its register port, as a 48K or 128K without it has no ULAplus ports: until then
// they are ordinary ports, with their contention and the floating bus (Butler's Timing Tests, Test 35, reads 0xff3b)
bool ULA_ulaplus_enabled = false;

static int tacts_per_frame;
static int first_byte_pixel_tact_index;
static uint32_t screen_buffer[3][ULA_FRAME_SIZE];
static int screen_buffer_index = 0;
static uint32_t* screen_buffer_ptr = screen_buffer[0];
static uint8_t jailbars_buffer[2][ULA_JAILBARS_SIZE];      // Indexed like screen_buffer: the frame being drawn and the last one
static bool jailbars_drawn[2];
static bool jailbars_clear_pending;          // The jailbars of the current buffer are cleared when its frame starts being drawn
static TactInfo* tact_info;
static int* draw_tacts;                 // The T-states of the frame that draw something, in order
static int draw_tact_count;
static int next_draw;                   // Index in draw_tacts of the first one not drawn yet in this frame
static uint32_t attr_ink[0x100];
static uint32_t attr_paper[0x100];
static uint32_t border_color[0x100][0x08];
static int disable_render_counter = 0;
static bool jailbars_requested = false;
static int jailbars_cooldown = 0;
static Model_JailbarsMode jailbars_mode;
static bool jailbars_enabled;           // The setting, on a model with jailbars. Read once per frame
static bool non_mreq_contention;
static int snow_pixel_addr;
static int snow_attr_addr;
static int snow_active_phase = 0;
static uint8_t keyboard_rows[KEYBOARD_ROWS];

static bool plus_on;
static uint8_t flash_mask;              // 0xff on the frames where flash inverts the cells, 0x7f on the others. Set once per frame
static bool flash_bug;
static uint32_t last_cell_ink;          // Colours of the last screen cell drawn, without its flash: the flash bug may invert its last pixel
static uint32_t last_cell_paper;
static uint8_t plus_register;
static uint8_t plus_palette[ULAPLUS_PALETTE_SIZE];
static uint32_t plus_colors[ULAPLUS_PALETTE_SIZE];

static void read_jailbars_setting(void)
{
    jailbars_enabled = Settings_current.display.jailbars && jailbars_mode != MODEL_JAILBARS_MODE_NONE;

    if (!jailbars_enabled)
    {
        jailbars_requested = false;
    }
}

static void clear_jailbars(void)
{
    jailbars_clear_pending = false;

    if (jailbars_drawn[screen_buffer_index])
    {
        memset(jailbars_buffer[screen_buffer_index], 0, ULA_JAILBARS_SIZE);
        jailbars_drawn[screen_buffer_index] = false;
    }
}

static void render_up_to(int last_tact);
static void skip_drawn_tacts(void);

static inline void end_frame(void)
{
    render_up_to(tacts_per_frame - 1);
    next_draw = 0;

    ULA_current_tact = 0;
    ULA_current_frame++;
    flash_mask = (ULA_current_frame & FLASH_FRAME_BIT) ? 0xff : 0x7f;
    read_jailbars_setting();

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

    ULA_jailbars = jailbars_drawn[screen_buffer_index] ? jailbars_buffer[screen_buffer_index] : NULL;

    screen_buffer_index = 1 - screen_buffer_index;
    screen_buffer_ptr = screen_buffer[screen_buffer_index];

    // Cleared when the frame starts being drawn: a frame that isn't drawn keeps the picture of this buffer, and its jailbars
    jailbars_clear_pending = true;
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

// cell_addr is the pixel address of the cell in the frame (its column), pixel_addr and attr_addr what the ULA reads (snow changes them)
static inline void render_screen_cell(uint32_t* ptr, uint16_t cell_addr, uint16_t pixel_addr, uint16_t attr_addr)
{
    const uint8_t* screen = Memory_screen;
    const uint8_t pixels = screen[pixel_addr];
    const uint8_t attr = screen[attr_addr];
    uint32_t ink, paper;
    attribute_colors(attr, &ink, &paper);

    const __m256i bits = _mm256_setr_epi32(0x80, 0x40, 0x20, 0x10, 0x08, 0x04, 0x02, 0x01);
    const __m256i is_ink = _mm256_cmpeq_epi32(_mm256_and_si256(_mm256_set1_epi32(pixels), bits), bits);
    const __m256i colors = _mm256_blendv_epi8(_mm256_set1_epi32((int)paper), _mm256_set1_epi32((int)ink), is_ink);
    _mm256_storeu_si256((__m256i*)ptr, colors);

    // Flash bug: the flash signal is one pixel late, so the last pixel of a cell is inverted by the flash of the next cell instead
    // of its own. Here a flashing cell draws its last pixel without flash and inverts the last pixel of the cell before it (not in
    // column 0, after the border). After column 31 comes the border, which never flashes. Only seen where the pixel changes between
    // the two cells (https://sinclair.wiki.zxnet.co.uk/wiki/ZX_Spectrum_ULA)
    if ((attr & flash_mask & 0x80) && flash_bug && !plus_on)
    {
        // The colours are swapped by the flash: ink holds the paper colour and paper the ink colour
        ptr[7] = (pixels & 0x01) ? paper : ink;

        if (cell_addr & 0x1f)
        {
            ptr[-1] = (ptr[-1] == last_cell_ink) ? last_cell_paper : last_cell_ink;
        }

        last_cell_ink = paper;
        last_cell_paper = ink;
    }
    else
    {
        last_cell_ink = ink;
        last_cell_paper = paper;
    }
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
}

void ULA_render_catch_up(void)
{
    render_up_to(ULA_current_tact);
}

// The jailbars still follow each T-state while one is requested or cooling down
static inline void jailbars_tact(void)
{
    const TactInfo* t = &tact_info[ULA_current_tact];

    if (jailbars_cooldown)
    {
        jailbars_cooldown--;
    }

    const bool jailbars_here = (jailbars_mode == MODEL_JAILBARS_MODE_ALWAYS) || (jailbars_mode == MODEL_JAILBARS_MODE_SCREEN && t->floating_bus_address != NO_FLOATING_BUS_ADDRESS);
    if (jailbars_requested && !jailbars_cooldown && jailbars_here && t->screen_buffer_index < ULA_FRAME_SIZE)
    {
        jailbars_buffer[screen_buffer_index][t->screen_buffer_index >> 1] = JAILBAR;
        jailbars_drawn[screen_buffer_index] = true;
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

    if (Model_current->contended_memory)
    {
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

    // The gate array (+2A, +3) keeps the last byte it read on the bus, so every T-state gets the address of the last fetch.
    // In the T-state after the last fetch of a line (its 129th contended one) it starts another, of the next pixel byte, which
    // only shows during that T-state (Hikaru's +2A/+3 test on Spectramine, 0x01 at 14496).
    const bool gate_array = Model_current->has_port_1ffd;
    int extra_fetch_tacts[SCREEN_LINES];
    int16_t extra_fetch_addresses[SCREEN_LINES];
    int line = 0;
    if (Model_current->floating_bus || gate_array)
    {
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
    }

    if (gate_array)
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
        for (int i = 0; i < line; i++)
        {
            tact_info[extra_fetch_tacts[i]].floating_bus_address = extra_fetch_addresses[i];
        }
    }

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
    ULA_ulaplus_enabled = false;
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

// Advances the clock. Before each T-state whose count is a multiple of 16 the devices run; then the T-state is counted, the frame
// ends after its last one, and the new T-state is drawn. Done in runs up to the next device tick, without a call per T-state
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

        if (!disable_render_counter && jailbars_clear_pending)
        {
            clear_jailbars();
        }

        // The drawing catches up later (render_up_to): without jailbars to follow, the whole run at once
        if (disable_render_counter || (!jailbars_requested && !jailbars_cooldown))
        {
            ULA_tacts += run;
            ULA_current_tact += run;

            if (ULA_current_tact >= tacts_per_frame)
            {
                const int next_frame_tact = ULA_current_tact - tacts_per_frame;
                end_frame();
                ULA_current_tact = next_frame_tact;
            }

            continue;
        }

        while (run--)
        {
            ULA_tacts++;

            if (++ULA_current_tact == tacts_per_frame)
            {
                end_frame();
            }

            jailbars_tact();
        }
    }
}

static inline void contended_tacts(uint16_t addr, int tacts, bool allowed, bool force)
{
    const bool contended = (allowed & Memory_contended_bank[addr >> 14]) | (force & non_mreq_contention);
    tacts += tact_info[ULA_current_tact].contended_tacts & -(int)contended;

    advance(tacts);
}

void ULA_init(void)
{
    tacts_per_frame = Model_current->tacts_per_frame;
    first_byte_pixel_tact_index = Model_current->tacts_to_first_screen_byte % 4;
    jailbars_mode = Model_current->jailbars_mode;
    flash_bug = Model_current->has_flash_bug;
    read_jailbars_setting();
    non_mreq_contention = Model_current->contended_memory && !Model_current->contends_mreq_only;

    ulaplus_reset();
    build_tact_info();
    build_color_tables();

    snow_active_phase = 0;

    memset(jailbars_buffer, 0, sizeof(jailbars_buffer));
    jailbars_drawn[0] = jailbars_drawn[1] = false;
    jailbars_clear_pending = false;
    ULA_jailbars = NULL;

    ULA_current_tact = 0;
    ULA_tacts = 0;
    ULA_current_frame = 0;
    flash_mask = 0x7f;
    disable_render_counter = 0;
    ULA_port_data = 0xff;
    ULA_border_snow_tact = NO_BORDER_SNOW_TACT;
    ULA_border_snow_data = 0x00;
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
    contended_tacts(addr, 1, true, false);

    // 16K and 48K: only the accesses to the lower 16K of RAM, whose 4116 chips put noise on the +12 V rail. In the border this
    // draws the sparse diagonal lines of a real 48K. The 128K and +2 have their jailbars on the screen only, from every access
    if (jailbars_enabled && (jailbars_mode != MODEL_JAILBARS_MODE_ALWAYS || Memory_contended_bank[addr >> 14]))
    {
        jailbars_requested = true;
    }

    advance(tacts);
}

void ULA_m1_t4_tact(uint16_t addr)
{
    ULA_memory_access_tacts(addr, 2);

    // Snow when the refresh address (I) points to contended memory: 0x40-0x7f, or on the 128K also 0xc0-0xff with bank 1, 3, 5 or 7 paged
    if (Model_current->has_snow && !disable_render_counter && Memory_contended_bank[Z80_registers.i >> 6])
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

void ULA_io_pre_tacts(uint16_t addr)
{
    if (ULA_ulaplus_enabled && (addr == ULAPLUS_PORT_REGISTER || addr == ULAPLUS_PORT_DATA))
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
    const bool speaker = !Model_current->has_port_1ffd && !Tape_player_is_playing && (ULA_port_data & PORT_FE_SPEAKER) != 0;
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
    ULA_port_data = data;
}

void ULA_ulaplus_register_write(uint8_t value)
{
    ULA_ulaplus_enabled = true;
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
    skip_drawn_tacts();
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
    ULA_render_catch_up();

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
