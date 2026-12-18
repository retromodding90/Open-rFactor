/* SPDX-License-Identifier: MPL-2.0 */
/* Copyright (c) 2026 retromodding90 and the Open-rFactor contributors */
#pragma once

/* What the PC's own files share (the platform layer, the renderer); never included by the common code. */

#include <stddef.h>
#include <stdint.h>

#include "plat.h"

struct SDL_Window;

/* ---- settings: rfpc.ini beside rfpc.exe, then the command line (plat_pc.c) ---- rfpc.ini holds "Key=Value" lines (';'
   or '#' start a comment, [sections] are ignored); the command line gives "--key value" or "--key" (1) for the same
   keys, and wins. Keys: GameRoot, RunDir, the window (Width, Height, Fullscreen, Display, Refresh), Config.ini's
   display keys read over (WidescreenUI, FSAA, VSync, SubViews, ShaderLevel: gfx_pc.c), Validation, Headless, QuitAfter
   (tests: frames before the program ends itself), TestVolume, TestWindowed (tests: a full screen drawn in a window),
   and the options off by default (ExclusiveFullscreen, Tearing, NoFocusPause, NoOverlays, FFBRecord with
   FFBRecordMarkKey and FFBRecordMarkButton; ControllerHotPlug, on; docs/PORTING_PC.md). pc_setting_given: 1 when the
   key was given (a value, even 0). */
const char *pc_setting(const char *key, const char *def);
int pc_setting_int(const char *key, int def);
int pc_setting_given(const char *key);
/* 1 in a test run (an autotest.txt in the port's folder): TestVolume, no single instance, the log's cap (Headless). */
int pc_test_run(void);
/* 1 when the test run's autotest.txt holds that word: the platform's own test words, read before the game reads the
   file ("crashtest=render": vk_core.c). */
int pc_test_word(const char *word);
/* 1 for the dedicated program (dedicated.exe), or rfpc.exe given the game's word +dedicated (which it only answers):
   no controller, no sound device, no single instance's mutex. */
int pc_dedicated(void);

/* The folder of rfpc.exe, with '/' (UTF-8). */
const char *pc_exe_dir(void);

/* A line for log.txt: kept until main.c gives its writer (glview_set_log), then written through it; also echoed to the
   console. printf-like. */
void pc_log(const char *fmt, ...);
/* main.c's writer, given to the renderer (glview_set_log); the lines kept so far are written then. */
void pc_log_attach(void (*fn)(const char *line));
/* The report of a crash in log.txt (and crash.dmp), installed at the start (plat_pc_crash.c). */
void pc_crash_install(void);
/* A part of the start's step under way (plat_pc_crash.c; the window and the renderer's: the Vulkan layers, the window,
   the Vulkan instance...), said in log.txt as the steps are and watched as one, so that a crash or a part that lasts
   names "<the step>: <the part>". Nothing once the start is over (a device made again after a loss is no start). */
void pc_watch_substep(const char *what);

/* ---- the Vulkan layers the loader adds by itself (plat_pc_vklayers.c) ----
   pc_vk_layers_start: the loader and each implicit layer (the overlays of other programs, the driver's own) written to
   log.txt before Vulkan starts; with the option NoOverlays (the launcher's "Start without overlays"), all of them
   turned off for this program alone, in its own environment. pc_vk_module_named: for the crash report, what a module
   of the process is to Vulkan, in words ("the Vulkan layer VK_LAYER_X (...), its library ..." 1, "the Vulkan loader,
   ..." 2), 0 when neither; nothing is allocated. */
void pc_vk_layers_start(void);
int pc_vk_module_named(const wchar_t *path, char *out, size_t cap);
/* The processor's time by function (plat_pc_sample.c, a test tool: option SampleEvery): started at plat_start, each
   thread_create's thread watched from its start under its name, the report written at plat_exit. */
void pc_sample_init(void);
void pc_sample_thread_self(const char *name);
void pc_sample_thread_end(void);
void pc_sample_report(void);
/* The log's line of what the run did on the network (plat_pc_net.c), at its end. */
void pc_net_report(void);
void pc_net_address_asked(void); /* (one more address read over HTTPS, plat_pc_https.c) */

/* An error the player must see (no game folder, no Vulkan): a message box, and the log; without a window (Headless)
   the standard error instead of the box, and plat_exit then ends the program with the exit code 1. */
void pc_fatal(const char *title, const char *text);
/* Why the renderer refused this machine, in one short sentence for the player (vk_core.c: the card, its Vulkan, what it
   lacks), said by gfx_init's message box; printf-like. pc_gfx_refusal_text: that sentence, "" when none was given. */
void pc_gfx_refusal(const char *fmt, ...);
const char *pc_gfx_refusal_text(void);
/* A function plat_exit calls before the program ends (the renderer's shutdown: its validation report). */
void pc_on_exit(void (*fn)(void));

/* ---- the window (plat_pc_input.c: made from rfpc.ini, its events read; the renderer draws on it) ----
   pc_window_open makes the game's window (Vulkan, resizable, high density): Width x Height pixels of the surface,
   Fullscreen (1: borderless at the desktop's definition and frequency; with ExclusiveFullscreen=1 the display mode
   closest to Width x Height at Refresh Hz), Display (0 the primary). Without Width, Height or Fullscreen: the desktop
   in borderless full screen (spec_pc_video 7.2). 0 on failure. */
struct SDL_Window *pc_window_open(void);
/* Option RenderScale (1 by default): the surface's pixels over the window's (plat_pc_input.c). */
float pc_render_scale(void);

/* Option UseConfigVideoMode (off by default; plat_pc_vidmode.c, spec_pc_video 2.1, 9.13): the mode Config.ini's
   VideoMode names in the game's own list of the VideoDriver adapter's modes, built with Direct3D 9 as the game builds
   it; WindowedMode for a window of that size (fixed, as the game's) instead of full screen at that frequency. 0 (why
   says it) when the game itself would not open it (another adapter than VideoGUID, an index past the list: the game
   runs rF Config.exe then): the PC's own window is used. */
typedef struct PcVideoMode {
    int w, h, refresh, windowed;
    int index, count;           /* VideoMode and the length of the game's list */
    int screen_x, screen_y;     /* the adapter's screen on the desktop, when screen_known */
    int screen_known;
    char adapter[128], guid[64];
} PcVideoMode;
int pc_config_video_mode(PcVideoMode *out, char *why, size_t cap);
struct SDL_Window *pc_window(void);
/* 1 while the game's window is a window (not full screen): the game's WindowedMode, for the keyboard's rule. */
int pc_window_windowed(void);
/* 1 with the exclusive full screen of the options (ExclusiveFullscreen, UseConfigVideoMode in full screen). */
int pc_window_exclusive(void);
/* The exclusive full screen's order (docs/PORTING_PC.md, "The start's safety: Vulkan's layers, the exclusive full
   screen and the safe start"): pc_window_open leaves a window that starts in full screen borderless at the desktop's
   mode, its display mode only chosen (pc_window_exclusive_pending 1); vkg_init sets it once Vulkan is made and has
   shown a first picture (pc_window_exclusive_apply: 1 when the display's mode was set). pc_window_exclusive_set: 1 once
   the window has its exclusive mode, from then on the swapchain's exclusive mode is the program's to take (vk_core.c).
   */
int pc_window_exclusive_pending(void);
int pc_window_exclusive_apply(void);
int pc_window_exclusive_set(void);
/* The surface without a window (Headless): Width x Height, else 1280 x 720. */
void pc_surface_default(int *w, int *h);
/* Tests: a capture asked by the test commands (window.txt), its name copied into name; 1 once. */
int pc_capture_take(char *name, size_t cap);
/* Tests (window.txt "devicelost", "surfacelost"; vk_frame.c): the next presentation answers VK_ERROR_DEVICE_LOST, or
   the next acquisition VK_ERROR_SURFACE_LOST_KHR (surface 1); the renderer then does what it does after a real loss. */
void pc_gfx_test_lost(int surface);
/* Tests (window.txt "gpuaddr 0xADDRESS"; vk_core.c, with the option Checkpoints): what holds that GPU address, to log.txt. */
void pc_gfx_test_addr(unsigned long long addr);
/* Tests (window.txt "recthreads N"; vk_frame.c): the passes recorded by N workers from the next frame, 0 none. */
void pc_gfx_test_record(int workers);

/* ---- the game's controllers and force feedback through DirectInput (plat_pc_dinput.c) ----
   pc_joy_start lists the game controllers (JOY1 to JOY3) once, at the start; pc_joy_read reads them (plat_pad_read,
   once a frame); pc_joy_shutdown frees the effects and the devices (plat_exit). */
void pc_joy_start(void);
void pc_joy_read(void);
void pc_joy_shutdown(void);
/* The game's window (its HWND, pc_window_open): DirectInput's cooperative window from then on, and the game's keyboard
   opened on it (plat_keyboard_flags). pc_kbd_read: the keyboard's 256 DIK keys, 0 without the DirectInput keyboard. */
void pc_joy_window(void *hwnd);
int pc_kbd_read(unsigned char keys[256]);
/* Tests (window.txt "xpad on" without an XInput pad in a slot): the simulated pad in the first empty slot. */
void pc_joy_take_simulated(void);
/* Tests (window.txt "joysim ...", and joysim.txt at the start of a test run): game controllers of the tests, listed in
   an order of their choice instead of the machine's, plugged in and out, moved; the slots' rules act on them as on real
   devices (~Controllers Keep Their Slots, ControllerHotPlug). 1 when the line was one. */
int pc_joy_test_command(const char *line);

/* ---- the XInput pads among the game's controllers (plat_pc_xinput.c; port choice ~XInput Pads) ----
   plat_pc_dinput.c gives a slot to a device DirectInput lists whose HID path is an XInput one ("IG_"): pc_xpad_attach
   ties it to an SDL gamepad of the XInput family (its path, else its vendor and product, else the first left) and
   shows it to the game as a DirectInput device with its triggers also on S0 and S1 and its motors as actuators X and
   Y; 0 when none is found (the slot is then DirectInput's). pc_xpad_read: the slot's state once a frame (0: the pad
   went away, its last values kept); pc_xpad_reattach: found again. The force feedback of such a slot is played on the
   motors (pc_xpad_ffb_*: handles of their own, pc_xpad_ffb_handle). pc_xpad_frame: once a frame, the motors sent. */
int pc_xpad_attach(int slot, const char *hid_path, unsigned vendor, unsigned product, int quiet);
void pc_xpad_detach(int slot);
int pc_xpad_in(int slot);
void pc_xpad_info(int slot, PlatJoyInfo *out);
int pc_xpad_read(int slot, PlatJoyState *out);
/* An XInput slot's state untouched (plat_joy_xpad): the sticks centred, the triggers released, nothing pressed. */
void pc_xpad_rest(PlatJoyState *out);
/* The input thread's sample of an XInput slot (plat_joy_sample, under plat_pc_dinput.c's lock): the pad read now through
   XInput (XInputGetState of its user index), its buttons past XInput's ten (Guide, Share, paddles) and a pad of
   unknown index as the frame read them; the simulated pad as it stands. 0 when the pad is away. */
int pc_xpad_sample(int slot, PlatJoyState *out);
int pc_xpad_reattach(int slot);
int pc_xpad_ffb_device(int slot, int gain);
int pc_xpad_ffb_create(const PlatFfbEffect *e);
int pc_xpad_ffb_update(int handle, const PlatFfbEffect *e);
int pc_xpad_ffb_start(int handle, int iterations);
void pc_xpad_ffb_stop(int handle);
void pc_xpad_ffb_free(int handle);
int pc_xpad_ffb_handle(int handle);
void pc_xpad_ffb_release(int slot);
void pc_xpad_ffb_actuators(int slot, int on);
void pc_xpad_frame(void);
void pc_xpad_shutdown(void);
/* Tests (window.txt): "xpad ..." (the simulated pad) and "command NAME [V]" (a command as the game read it); 1 when the
   line was one of them. pc_xpad_sim_menu: the simulated pad for the menus' pad (SDL's buttons by position in the order
   A B X Y LB RB Back Start LS RS Guide Share P1..P4, the cross pad up 1 right 2 down 4 left 8, the axes LX LY RX RY
   LT RT as SDL gives them); 0 while it is off. */
int pc_xpad_test_command(const char *line);
int pc_xpad_sim_menu(unsigned *buttons, unsigned *dpad, short axes[6]);

/* The menus' pad: 1 when the last input of the menus came from a gamepad (not the keyboard nor the mouse): a text box
   then opens the port's keyboard, which the pad drives, rather than the system's typing (plat_pc_input.c). */
int pc_gamepad_last(void);

/* ---- paths (plat_pc_fs.c) ----
   UTF-8 to the system's UTF-16 and back. pc_wide returns a malloc'd string (0 on failure). */
wchar_t *pc_wide(const char *utf8);
int pc_utf8(const wchar_t *wide, char *out, size_t cap);
/* The installation's UserData copied to run/UserData at the first start (never written back). */
void pc_userdata_setup(void);
