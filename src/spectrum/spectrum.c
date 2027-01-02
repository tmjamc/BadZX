#include "spectrum.h"

#include <stdbool.h>
#include "compiler.h"
#include "settings.h"
#include "models.h"
#include "memory.h"
#include "z80.h"
#include "ula.h"
#include "keyboard.h"
#include "beeper.h"
#include "ay_3_8912.h"
#include "dac.h"
#include "wd_1793.h"
#include "divmmc.h"
#include "folder_card.h"
#include "zx_printer.h"
#include "tape.h"
#include "tape_player.h"
#include "tape_ear_tracker.h"
#include "tape_saver.h"
#include "pokes.h"
#include "memory_search.h"
#include "audio.h"
#include "u_pd_765_a.h"
#include "floppy_sound.h"
#include "rzx.h"
#include "rewind.h"
#include "debugger.h"

#ifdef _CRTDBG_MAP_ALLOC
#include <crtdbg.h>
#endif

#define BETA_DISK_ROM_EXIT_ADDRESS          0x4000
#define BETA_DISK_ROM_ENTRY_PC_HIGH_BYTE    0x3d

#define SEEK_DRAWN_FRAMES                   6 // The last ones, for GigaScreen and the flash bug, which use the previous ones. The frames of a recording around a cut can be very short

#define MAGIC_BUTTON_FRAMES                 50 // What the button waits for an instruction outside the ROM

#define FRAME_END_TACTS                     24 // The longest instruction takes 23 there, without contention

#define KEYBOARD_ROWS                       8

#define FLAG_CARRY                          0x01

#define TAPE_LD_BYTES_TRAP_ADDRESS          0x056c
#define INTERRUPT_ROUTINE_ADDRESS           0x0038
#define INTERRUPT_ROUTINE_RET_ADDRESS       0x0052
#define LD_BYTES_ADDRESS                    0x0556
#define LD_BYTES_END_ADDRESS                0x0604

bool Spectrum_throttle = false;

static bool frame_stopped = false; // The debugger stopped in the middle of a frame
static int stopped_frame;

static int run_ahead_frames = 0; // Of the frame in progress

static bool magic_button_pressed = false;
static bool magic_button_missed = false;
static int magic_button_frame;

static inline void update_beta_disk_rom(void)
{
    if (Memory_beta_disk_rom_enabled)
    {
        if (Z80_registers.pc.w >= BETA_DISK_ROM_EXIT_ADDRESS)
        {
            Memory_set_beta_disk_rom(false);
        }
    }
    else if (Memory_active_rom_page == Model_current->basic_rom_page && Z80_registers.pc.b.h == BETA_DISK_ROM_ENTRY_PC_HIGH_BYTE)
    {
        Memory_set_beta_disk_rom(true);
    }
}

// Returns true if the CPU has taken the NMI: a step of its own, as the interrupts
static NO_INLINE bool step_magic_button(void)
{
    if (!Spectrum_has_magic_button())
    {
        magic_button_pressed = false;
        return false;
    }

    if (Z80_registers.pc.w < BETA_DISK_ROM_EXIT_ADDRESS)
    {
        if (ULA_current_frame - magic_button_frame >= MAGIC_BUTTON_FRAMES)
        {
            magic_button_pressed = false;
            magic_button_missed = true;
        }
        return false;
    }

    if (!Z80_request_nmi())
    {
        return false;
    }

    magic_button_pressed = false;
    Memory_page_scorpion_button();
    return true;
}

// Asked only 1 T-state before the interrupt signal
static NO_INLINE bool is_interrupt_early(void)
{
    return Settings_current.quirks.late_timings
        && (Model_current->late_timings == MODEL_LATE_TIMINGS_ALWAYS || (Model_current->late_timings == MODEL_LATE_TIMINGS_AFTER_FETCH && Z80_ended_in_fetch()));
}

// The T-states left of the interrupt signal of the ULA, 0 when it's not active
static inline int interrupt_signal_tacts_left(void)
{
    const int tact = ULA_current_tact - Model_current->interrupt_tact;
    if (tact >= 0 && tact < Model_current->interrupt_signal_tacts)
    {
        return Model_current->interrupt_signal_tacts - tact;
    }

    return tact == Model_current->tacts_per_frame - 1 && is_interrupt_early() ? Model_current->interrupt_signal_tacts + 1 : 0;
}

static inline bool is_interrupt_signal_active(void)
{
    return interrupt_signal_tacts_left() > 0;
}

// The traps write or read the memory without INs, so the CPU would leave the recording during RZX playback, or make one that can't play
static inline bool is_instant_tape_enabled(void)
{
    return Settings_current.devices.tape_instant_loading && !Rzx_playing && !Rzx_recording;
}

// LD-BYTES, SA-BYTES and the interrupt routine only live at these addresses in the 48K BASIC ROM, so nothing must happen with any other
// ROM paged in, nor with a ROM of the user that has other routines there. Returns false if the CPU must wait
static NO_INLINE bool step_tape_routines(void)
{
    switch (Z80_registers.pc.w)
    {
        // Some loaders turn the interrupts on between two blocks without a pause (47loader): if one comes there, the scan of the keyboard
        // makes them miss the start of the next block. With the instant load the tape waits for it, more or less as in Fuse
        case INTERRUPT_ROUTINE_ADDRESS:
            if (Tape_player_is_playing && is_instant_tape_enabled() && Memory_is_ld_bytes_paged())
            {
                Tape_player_hold();
            }
            break;

        case INTERRUPT_ROUTINE_RET_ADDRESS:
            Tape_player_release();
            break;

        case TAPE_LD_BYTES_TRAP_ADDRESS:
            if (is_instant_tape_enabled() && !Tape_player_is_loading && Memory_is_ld_bytes_paged())
            {
                if (!Tape_player_instant_load() && !Tape_player_is_playing)
                {
                    Tape_player_play(false);
                }
            }
            break;

        case TAPE_SAVER_START_ADDRESS:
            if (!Memory_is_sa_bytes_paged())
            {
                break;
            }

            if (!is_instant_tape_enabled())
            {
                Tape_saver_start_block();
                break;
            }

            // SPACE can be the "any key" of the ROM, still pressed. It would be a BREAK right after an instant block, but not after the
            // seconds of a real one
            if (ULA_is_space_pressed())
            {
                ULA_tact();
                return false;
            }

            Tape_saver_save_instantly();
            break;

        case TAPE_SAVER_BREAK_ADDRESS:
            if (Tape_saver_is_saving && !(Z80_registers.af.b.l & FLAG_CARRY))
            {
                Tape_saver_cancel_block();
            }
            break;

        case TAPE_SAVER_END_ADDRESS:
            if (Tape_saver_is_saving)
            {
                Tape_saver_end_block();
            }
            break;
    }

    return true;
}

static FORCE_INLINE void step_cpu(void)
{
    if (Settings_current.devices.beta_disk)
    {
        if (magic_button_pressed && step_magic_button())
        {
            return;
        }

        update_beta_disk_rom();
    }

    if (Tape_ear_tracker_active)
    {
        Tape_player_track_ear_bit();
    }

    // Most of the instructions only need this comparison
    if ((uint16_t)(Z80_registers.pc.w - INTERRUPT_ROUTINE_ADDRESS) <= TAPE_LD_BYTES_TRAP_ADDRESS - INTERRUPT_ROUTINE_ADDRESS && !step_tape_routines())
    {
        return;
    }

    if (ULA_current_tact < Model_current->tacts_per_frame - FRAME_END_TACTS)
    {
        Z80_execute_instruction();
    }
    else
    {
        Z80_execute_instruction_at_frame_end();
    }
}

static NO_INLINE void step_divmmc(void)
{
    const uint16_t pc = Z80_registers.pc.w;
    if (!DivMMC_before_fetch(pc))
    {
        return;
    }

    step_cpu();
    DivMMC_after_fetch(pc);
}

// Inlined by force in the loop of the frames, as it has several callers. The RZX ones are kept out of that loop
static FORCE_INLINE void step(void)
{
    if (DivMMC_connected && !Rzx_playing)
    {
        step_divmmc();
        return;
    }

    step_cpu();
}

// RZX playback: the interrupts come from the recording, at the end of each frame's count of fetches
static NO_INLINE void step_rzx(void)
{
    if (Z80_fetch_count >= Rzx_frame_fetches)
    {
        Rzx_playback_frame_end();
        return;
    }

    if (Rzx_take_over_pending && !is_interrupt_signal_active() && Rzx_take_over())
    {
        return;
    }

    step();

    if (Rzx_interrupt_after_instruction)
    {
        Rzx_interrupt_after_instruction = false;
        Z80_request_interrupt();
    }
}

// RZX recording: a frame ends at the first instruction of each interrupt signal, where the interrupt is taken even right after an EI,
// as the playback does. The recording (or its new block) starts outside the signal.
static NO_INLINE void step_record(void)
{
    if (is_interrupt_signal_active())
    {
        if (Rzx_record_interrupt_signal())
        {
            return;
        }
    }
    else if (Rzx_record_block_pending || Rzx_record_bookmark_pending)
    {
        Rzx_record_start_block();
    }

    step();
}

static void start_frame(void)
{
    frame_stopped = false;
    Audio_start_frame();
}

// Without sound nor the debugger (Rewind_previewing)
static void emulate_hidden_frame(void)
{
    start_frame();

    const int frame = ULA_current_frame;
    while (frame == ULA_current_frame)
    {
        if (!is_interrupt_signal_active() || !Z80_request_interrupt())
        {
            step();
        }
    }
}

// The saved state of the machine doesn't have the buttons that wait for the CPU
static bool can_run_ahead(void)
{
    return !Rzx_playing && !Rzx_recording && !Debugger_active && !frame_stopped && !Spectrum_throttle && !magic_button_pressed && !DivMMC_is_nmi_waiting();
}

// An instruction or an interrupt. Returns false at the end of an RZX playback
static FORCE_INLINE bool step_machine(void)
{
    if (Rzx_playing)
    {
        step_rzx();
        return !Rzx_playback_at_end;
    }

    if (Rzx_recording)
    {
        step_record();
        return true;
    }

    const bool interrupt_requested = is_interrupt_signal_active() && Z80_request_interrupt();

    if (!interrupt_requested)
    {
        step();
    }

    return true;
}

// The same loop as the one of Spectrum_emulate_frame, on its own so that the debugger costs nothing when it isn't used
static NO_INLINE bool emulate_frame_with_debugger(int frame)
{
    while (frame == ULA_current_frame)
    {
        if (Debugger_check())
        {
            frame_stopped = true;
            stopped_frame = frame;
            return false;
        }

        // The end of a playback. Only with breakpoints, it's the same as without the debugger
        if (!step_machine())
        {
            if (Debugger_has_order())
            {
                Debugger_stop();
            }
            return false;
        }
    }

    return true;
}

int Spectrum_interrupt_signal_tacts_left(void)
{
    return interrupt_signal_tacts_left();
}

void Spectrum_init(void)
{
    Spectrum_forget_stopped_frame();

    // A custom model that can't be started leaves its base, and the reason in Model_rom_error
    const Settings_Hardware* hardware = &Settings_current.hardware;
    if (hardware->custom_model < 0 || hardware->custom_model >= hardware->custom_model_count || !Model_set_custom(hardware->custom_model))
    {
        Model_set(Model_get_info(hardware->model_id));
    }

    Memory_init();
    DivMMC_load();
    DivMMC_reset();
    Z80_init();
    ULA_init();
    Beeper_init();
    AY_init();
    DAC_init();
    ZX_printer_reset();
    WD_reset();
    UPD_reset();
    Floppy_sound_init();
    Tape_player_stop();
}

void Spectrum_clean_up(void)
{
    Rzx_playback_stop(RZX_PLAYBACK_STOPPED);
    Rzx_record_stop();
    Rzx_record_discard();
    Tape_clean_up();
    Tape_saver_clean_up();
    Pokes_clean_up();
    Memory_search_clean_up();
    WD_clean_up();
    UPD_clean_up();
    Rewind_clear();
    ULA_clean_up();
    DivMMC_clean_up();
    ZX_printer_clean_up();
    Memory_clean_up();
}

// The CPU is inside LD-BYTES, where it waits for the tape and loads it
bool Spectrum_is_loading_with_rom(void)
{
    return Z80_registers.pc.w >= LD_BYTES_ADDRESS && Z80_registers.pc.w <= LD_BYTES_END_ADDRESS && Memory_is_ld_bytes_paged();
}

void Spectrum_reset(void)
{
    Rzx_playback_stop(RZX_PLAYBACK_STOPPED);

    Spectrum_forget_stopped_frame();
    Audio_clear_buffers();

    Memory_clean_up();
    Memory_init();
    DivMMC_reset();
    Pokes_forget_changes();
    Memory_search_machine_replaced();

    Z80_init();

    ULA_clean_up();
    ULA_init();

    Beeper_init();

    AY_init();
    DAC_init();
    ZX_printer_reset();

    WD_reset();
    UPD_reset();

    Tape_player_stop();
    Tape_saver_cancel_block();
    Keyboard_stop_typing();

    Rzx_record_break();
}

void Spectrum_forget_stopped_frame(void)
{
    frame_stopped = false;
    magic_button_pressed = false;
}

// An RZX recording has no NMIs, so it would be out of sync
bool Spectrum_has_magic_button(void)
{
    return Model_current->id == MODEL_SCORPION_256K_ID && Settings_current.devices.beta_disk && !Rzx_playing && !Rzx_recording;
}

void Spectrum_press_magic_button(void)
{
    magic_button_pressed = true;
    magic_button_missed = false;
    magic_button_frame = ULA_current_frame;
}

bool Spectrum_take_magic_button_missed(void)
{
    const bool missed = magic_button_missed;
    magic_button_missed = false;
    return missed;
}

bool Spectrum_emulate_frame(void)
{
    const int frame = frame_stopped ? stopped_frame : ULA_current_frame;
    if (!frame_stopped)
    {
        Audio_start_frame();
        Memory_search_write_frozen();
    }
    frame_stopped = false;

    if (Debugger_active)
    {
        if (!emulate_frame_with_debugger(frame))
        {
            return !frame_stopped;
        }
    }
    else
    {
        while (frame == ULA_current_frame)
        {
            if (!step_machine())
            {
                return true; // In the middle of a frame, which isn't heard
            }
        }
    }

    // Its window shows the paper while it prints
    ZX_printer_update();

    Folder_card_end_frame();

    Audio_end_frame();
    return true;
}

void Spectrum_save_step(void)
{
    Rewind_save_step(frame_stopped);
}

void Spectrum_step_back(void)
{
    bool in_frame;
    if (!Rewind_step_back(&in_frame))
    {
        return;
    }

    // The frame goes on from there, but its sound starts again
    Audio_start_frame();
    frame_stopped = in_frame;
    stopped_frame = ULA_current_frame;
    Debugger_go_back();
}

void Spectrum_show_rewind(int index)
{
    Rewind_restore(index);

    const uint8_t rows[KEYBOARD_ROWS] = { 0 };
    ULA_set_keyboard_rows(rows);

    Rewind_previewing = true;
    for (int i = 0; i < SEEK_DRAWN_FRAMES; i++)
    {
        ULA_update_render_skipping(false);
        ULA_start_bus_noise();
        emulate_hidden_frame();
    }
    Rewind_previewing = false;

    // The picture stays, with its noise
    const uint8_t* bus_noise = ULA_bus_noise;
    Rewind_restore(index);
    ULA_bus_noise = bus_noise;
}

void Spectrum_prepare_run_ahead(int frames)
{
    run_ahead_frames = can_run_ahead() ? frames : 0;
    if (run_ahead_frames > 0)
    {
        ULA_draw_only_after(run_ahead_frames);
    }
}

void Spectrum_run_ahead(void)
{
    // If it can't go on, the last picture stays for a frame
    if (run_ahead_frames == 0 || !can_run_ahead() || !Rewind_start_run_ahead())
    {
        return;
    }

    for (int i = 0; i < run_ahead_frames; i++)
    {
        Memory_search_write_frozen();
        emulate_hidden_frame();
    }

    Rewind_end_run_ahead();
}

bool Spectrum_seek_rzx(uint32_t frame, int frames_max)
{
    // Not while the recording is about to go on from here
    if (!Rzx_playing || Rzx_take_over_pending)
    {
        return true;
    }

    const uint32_t target = min(frame, Rzx_frames_total - 1);
    if (!Rzx_playback_restore(target))
    {
        return true;
    }

    for (int i = 0; i < frames_max && Rzx_playing && Rzx_frames_played < target; i++)
    {
        start_frame();
        ULA_update_render_skipping(target - Rzx_frames_played > SEEK_DRAWN_FRAMES);
        ULA_start_bus_noise();

        const int ula_frame = ULA_current_frame;
        while (ula_frame == ULA_current_frame && Rzx_playing && Rzx_frames_played < target)
        {
            step_rzx();
        }
    }

    return !Rzx_playing || Rzx_frames_played >= target;
}

void Spectrum_tact(void)
{
    if (WD_enabled)
    {
        WD_tact();
    }

    if (Model_current->id == MODEL_ZX_SPECTRUM_128K_PLUS3_ID)
    {
        UPD_tact();
    }

    if (Settings_current.devices.ay_3_8912)
    {
        AY_tact();
    }

    Audio_tact();
}

void Spectrum_set_throttle(bool throttle)
{
    Spectrum_throttle = throttle;
}

bool Spectrum_update_throttling(void)
{
    ULA_update_render_skipping(Spectrum_throttle);
    ULA_start_bus_noise();
    return Spectrum_throttle;
}
