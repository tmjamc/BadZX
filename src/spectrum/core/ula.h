#ifndef ULA_H
#define ULA_H

#include <stdint.h>
#include <stdbool.h>

#define ULA_FRAME_BORDER 48
#define ULA_FRAME_WIDTH  (ULA_FRAME_BORDER + 256 + ULA_FRAME_BORDER)
#define ULA_FRAME_HEIGHT (ULA_FRAME_BORDER + 192 + ULA_FRAME_BORDER)
#define ULA_FRAME_SIZE   (ULA_FRAME_WIDTH * ULA_FRAME_HEIGHT)

#define ULA_SCREEN_WIDTH  256
#define ULA_SCREEN_HEIGHT 192

// With ULAplus disabled in the settings these are ordinary ports, with their contention and the floating bus: a Spectrum
// without it has none (Butler's 48K Timing Tests, Test 35, reads 0xff3b, and fails with ULAplus)
#define ULAPLUS_PORT_REGISTER 0xbf3b
#define ULAPLUS_PORT_DATA     0xff3b

// The noise of the CPU's bus cycles (bus_noise in Model_Info): one byte per T-state (2 pixels) of the frame, the number of
// accesses outside the ROM (0x4000-0xffff) made there. ULA_bus_noise is the last drawn frame's, NULL when it has none. Drawn by jailbars.frag
#define ULA_BUS_NOISE_WIDTH (ULA_FRAME_WIDTH / 2)
#define ULA_BUS_NOISE_SIZE  (ULA_BUS_NOISE_WIDTH * ULA_FRAME_HEIGHT)

#define ULA_PLUS_PALETTE_SIZE 64

// What the ULA has besides the border and the T-state of a snapshot
typedef struct
{
    int device_tact;        // Of the clock, inside the period of the devices
    int current_frame;      // The flash follows it
    int snow_active_phase;
    uint8_t port_data;
    bool plus_mode;
    uint8_t plus_register;
    uint8_t plus_palette[ULA_PLUS_PALETTE_SIZE];
    double ear_charge;      // Of the EAR input, when the speaker bit changed last
    int speaker_tacts;      // Since then
} ULA_InternalState;

// The pictures, and the point where the frame is being drawn: what the state above leaves out, as a new frame draws it again
typedef struct
{
    uint32_t buffers[3][ULA_FRAME_SIZE];
    uint8_t bus_noise[2][ULA_BUS_NOISE_SIZE];
    int buffer_index;
    int frame_buffer_index; // Of ULA_frame, and of the one before
    int previous_frame_buffer_index;
    int frame_number;
    int previous_frame_number;
    int next_draw;
    int first_draw;
    int disable_render_counter;
    int bus_noise_index;
    bool has_bus_noise;
    bool bus_noise_on;
    int snow_pixel_addr;
    int snow_attr_addr;
    uint8_t last_cell_attr;
    uint8_t last_cell_ink_pixels;
    int64_t border_snow_tact;
    uint8_t border_snow_data;
} ULA_Picture;

extern const uint32_t* ULA_frame;          // The last frame drawn
extern const uint32_t* ULA_previous_frame; // And the one before, which GigaScreen mixes with it (display.c)
extern int ULA_frame_number;               // ULA_current_frame at the end of each one
extern int ULA_previous_frame_number;
extern const uint8_t* ULA_bus_noise;
extern int ULA_current_tact; // Inside the frame, which starts at the top border
extern int64_t ULA_tacts; // The clock of the devices, which goes on from a frame to the next
extern int64_t ULA_contended_tacts;        // The ones that the CPU has waited, since BadZX was started: only to compare two moments
extern int ULA_current_frame;
extern uint8_t ULA_port_data; // The last value written to the port 0xfe
extern int64_t ULA_border_snow_tact;
extern uint8_t ULA_border_snow_data;

void ULA_init(void);
void ULA_clean_up(void);
// These move the clock, and everything with it, as the CPU uses the bus. With contention they also wait, if addr is in contended memory
void ULA_tact(void); // One T-state without contention
// A cycle of this many T-states, which can only wait before the first one
void ULA_memory_tacts(uint16_t addr, int tacts);
// T-states of the CPU without an access, but with addr on the bus: they wait one by one, except on the +2A and +3
void ULA_internal_tacts(uint16_t addr, int tacts);
// A read or a write, which takes 1 + tacts. It also stores the bus noise
void ULA_memory_access_tacts(uint16_t addr, int tacts);
// The whole fetch of an opcode, 4 T-states, with the refresh and its snow
void ULA_m1_t4_tact(uint16_t addr);
// An access to a port: its first T-state, the wait before a write, and the next two. The last one is a ULA_tact
void ULA_io_pre_tacts(uint16_t addr);
void ULA_io_write_wait(uint16_t addr);
void ULA_io_post_tacts(uint16_t addr);
uint8_t ULA_io_read(uint16_t addr); // The port 0xfe: the keyboard and the EAR. It also looks for loaders (tape_player.h)
uint8_t ULA_read_bus(void); // The floating bus: what the ULA is reading now, or 0xff
uint8_t ULA_read_gate_array_bus(void); // The one of the +2A and +3
void ULA_port_write(uint8_t data);
void ULA_set_current_tact(int tact); // After loading a snapshot, for example. What is before it isn't drawn
// Moves the clock without the CPU (RZX playback, up to an interrupt that the recording places later)
void ULA_advance_tacts(int tacts);
void ULA_ulaplus_register_write(uint8_t value);
void ULA_ulaplus_data_write(uint8_t value);
uint8_t ULA_ulaplus_data_read(void);
void ULA_set_keyboard_rows(const uint8_t* rows);
bool ULA_is_space_pressed(void);
void ULA_update_render_skipping(bool throttle); // Once per frame: with throttle, most of the frames aren't drawn
// Run-ahead: neither the frame that starts now nor the next ones are drawn, until this many have ended. The pictures, for GigaScreen too, are
// then only the drawn ones. The next ULA_update_render_skipping ends it
void ULA_draw_only_after(int frames);
void ULA_start_bus_noise(void); // Once per frame, after ULA_update_render_skipping
void ULA_render_catch_up(void); // Draws up to the current T-state. To be called before changing anything that is seen
// The pixel of the frame where the beam is, two for each T-state. Returns false if it's outside the frame
bool ULA_get_beam_position(int* x, int* y);
// The frame as a TV would show it at this moment: what is already drawn of the new one over the last one, and the same for the one before
void ULA_get_frame_in_progress(uint32_t* frame, uint32_t* previous_frame);
// Draws the bytes of a screen, without border, flash nor ULAplus. In the format of ULA_frame
void ULA_draw_screen(const uint8_t* screen, uint32_t* pixels);
void ULA_get_internal_state(ULA_InternalState* state);
// After ULA_init and ULA_set_current_tact, when the clock starts from 0
void ULA_set_internal_state(const ULA_InternalState* state);
void ULA_replace_clock(int64_t tacts); // Another value for ULA_tacts, without any time passing
void ULA_get_picture(ULA_Picture* picture); // Before ULA_get_internal_state: it draws up to this T-state
void ULA_set_picture(const ULA_Picture* picture); // After everything else, also ULA_tacts

#endif
