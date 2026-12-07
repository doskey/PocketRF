/* CardputerZero keyboard: Linux key codes -> Flipper buttons or text-edit
 * actions, the Esc hold-to-exit, and its on-screen hint. See cp0_keyboard.h. */
#include "cp0_keyboard_io.h"
#include "cp0_keymap.h"
#include <cp0_keyboard.h>
#include <furi.h>
#include <input/input.h>
#include <u8g2.h>
#include <ctype.h>
#include <string.h>

#define TAG "Cp0Kbd"

/* Overlay states: 1..100 is the Esc-hold progress. */
#define CP0_KBD_OVERLAY_NAV_HELP  200
#define CP0_KBD_OVERLAY_TEXT_HELP 201
#define CP0_KBD_OVERLAY_HEX_HELP  202

#define CP0_KBD_EXIT_HOLD_MS  5000
#define CP0_KBD_HOLD_SHOW_MS  400 /* start the exit progress bar after this */
#define CP0_KBD_HINT_MS       4000 /* Esc help card */
#define CP0_KBD_TYPE_HELP_MS  3000 /* typing help when a text/hex screen opens */
#define CP0_KBD_HELP_KEY_MS   10000 /* Fn+H */
#define CP0_KBD_TAP_MS        20 /* > INPUT_DEBOUNCE_TICKS on each edge */
#define CP0_KBD_KICK_TIMEOUT  1000
#define CP0_KBD_TAP_QUEUE     8

static struct {
    /* Shared with the GUI thread */
    volatile Cp0KbdMode mode;
    volatile bool upper;
    volatile bool kick_active;
    bool kick_swallow; /* GUI thread only */
    FuriMessageQueue* actions;

    /* Keyboard (Cp0Io) thread only */
    bool shift_l, shift_r, ctrl, caps;
    uint32_t kick_tick;
    Cp0Key pressed_as[KEY_MAX + 1];

    Cp0Key taps[CP0_KBD_TAP_QUEUE];
    uint8_t tap_head, tap_count;
    Cp0Key tap_key; /* being tapped, Cp0KeyNone when idle */
    bool tap_down;
    uint32_t tap_until;

    bool esc_down;
    uint32_t esc_tick;
    volatile uint8_t help_request; /* from set_mode: help to show, or 255 to clear */
    uint8_t help; /* Cp0KbdOverlay* help card shown until help_until */
    uint32_t help_until;
    uint8_t shown; /* last overlay state, to redraw on change */
} kbd;

void cp0_kbd_init(void) {
    kbd.actions = furi_message_queue_alloc(64, sizeof(Cp0KbdAction));
}

/* ---- GUI-thread side ---------------------------------------------------- */

void cp0_kbd_set_mode(Cp0KbdMode mode) {
    if(kbd.actions) furi_message_queue_reset(kbd.actions);
    kbd.kick_active = false;
    kbd.kick_swallow = false;
    kbd.mode = mode;
    kbd.help_request = mode == Cp0KbdModeText ? CP0_KBD_OVERLAY_TEXT_HELP :
                       mode == Cp0KbdModeHex  ? CP0_KBD_OVERLAY_HEX_HELP :
                                                255;
}

bool cp0_kbd_kick_event(uint8_t input_key, uint8_t input_type) {
    if(input_key != InputKeyOk) return false;
    if(input_type == InputTypePress) {
        kbd.kick_swallow = kbd.kick_active;
        return kbd.kick_swallow;
    }
    if(!kbd.kick_swallow) return false;
    if(input_type == InputTypeRelease) {
        kbd.kick_swallow = false;
        kbd.kick_active = false;
    }
    return true;
}

bool cp0_kbd_take(Cp0KbdAction* action) {
    return kbd.actions && furi_message_queue_get(kbd.actions, action, 0) == FuriStatusOk;
}

bool cp0_kbd_upper(void) {
    return kbd.upper;
}

/* ---- Keyboard-thread side ----------------------------------------------- */

static void cp0_kbd_tap(Cp0Key key) {
    if(kbd.tap_count == CP0_KBD_TAP_QUEUE) return;
    kbd.taps[(kbd.tap_head + kbd.tap_count++) % CP0_KBD_TAP_QUEUE] = key;
}

static void cp0_kbd_push(Cp0KbdActKind kind, char ch) {
    Cp0KbdAction a = {.kind = kind, .shift = kbd.shift_l || kbd.shift_r, .ch = ch};
    if(furi_message_queue_put(kbd.actions, &a, 0) != FuriStatusOk) {
        FURI_LOG_W(TAG, "action queue full");
    }
}

static void cp0_kbd_update_upper(void) {
    bool upper = (kbd.shift_l || kbd.shift_r) != kbd.caps;
    if(upper != kbd.upper) {
        kbd.upper = upper;
        if(kbd.mode == Cp0KbdModeText) cp0_kbd_push(Cp0KbdActRefresh, 0);
    }
}

static void cp0_kbd_show_help(uint8_t help, uint32_t ms) {
    kbd.help = help;
    kbd.help_until = furi_get_tick() + ms;
}

static uint8_t cp0_kbd_mode_help(void) {
    return kbd.mode == Cp0KbdModeText ? CP0_KBD_OVERLAY_TEXT_HELP :
           kbd.mode == Cp0KbdModeHex  ? CP0_KBD_OVERLAY_HEX_HELP :
                                        CP0_KBD_OVERLAY_NAV_HELP;
}

static bool cp0_kbd_help_visible(void) {
    return kbd.help && (int32_t)(kbd.help_until - furi_get_tick()) > 0;
}

/* Typing mode: a key press (or autorepeat) becomes an edit action. */
static void cp0_kbd_text_key(int code, bool builtin) {
    bool shift = kbd.shift_l || kbd.shift_r;
    switch(code) {
    case KEY_ENTER:
    case KEY_KPENTER:
        cp0_kbd_push(Cp0KbdActEnter, 0);
        return;
    case KEY_BACKSPACE:
        cp0_kbd_push(Cp0KbdActBackspace, 0);
        return;
    case KEY_DELETE:
        cp0_kbd_push(Cp0KbdActDelete, 0);
        return;
    case KEY_LEFT:
        cp0_kbd_push(Cp0KbdActLeft, 0);
        return;
    case KEY_RIGHT:
        cp0_kbd_push(Cp0KbdActRight, 0);
        return;
    case KEY_UP:
    case KEY_HOME:
        cp0_kbd_push(Cp0KbdActHome, 0);
        return;
    case KEY_DOWN:
    case KEY_END:
        cp0_kbd_push(Cp0KbdActEnd, 0);
        return;
    default:
        break;
    }
    if(kbd.ctrl) {
        if(code == KEY_A) cp0_kbd_push(Cp0KbdActSelectAll, 0);
        return;
    }
    char ch = builtin ? cp0_keymap_sym_char(code) : 0;
    if(ch) {
        cp0_kbd_push(Cp0KbdActChar, ch);
        return;
    }
    ch = (char)cp0_keymap_char(code, shift);
    if(ch == '\b' || ch == 0) return;
    if(isalpha((unsigned char)ch)) ch = kbd.upper ? toupper(ch) : tolower(ch);
    cp0_kbd_push(Cp0KbdActChar, ch);
}

void cp0_kbd_key(int code, int value, bool builtin) {
    if(code < 0 || code > KEY_MAX) return;
    bool pressed = value != 0;

    switch(code) {
    case KEY_LEFTSHIFT:
        kbd.shift_l = pressed;
        cp0_kbd_update_upper();
        return;
    case KEY_RIGHTSHIFT:
        kbd.shift_r = pressed;
        cp0_kbd_update_upper();
        return;
    case KEY_LEFTCTRL:
    case KEY_RIGHTCTRL:
        kbd.ctrl = pressed;
        return;
    case KEY_CAPSLOCK:
        if(value == 1) {
            kbd.caps = !kbd.caps;
            cp0_kbd_update_upper();
        }
        return;
    case KEY_ESC:
        if(value == 1) {
            kbd.esc_down = true;
            kbd.esc_tick = furi_get_tick();
        } else if(value == 0 && kbd.esc_down) {
            kbd.esc_down = false;
            /* Short press: Back while typing (Space types a space there),
             * elsewhere the hint, like the other CardputerZero apps. */
            if(kbd.mode != Cp0KbdModeNavigate) {
                cp0_kbd_tap(Cp0KeyBack);
            } else {
                cp0_kbd_show_help(CP0_KBD_OVERLAY_NAV_HELP, CP0_KBD_HINT_MS);
            }
        }
        return;
    case KEY_HELP: /* Fn+H: show or hide the key help */
        if(value == 1) {
            if(cp0_kbd_help_visible()) {
                kbd.help = 0;
            } else {
                cp0_kbd_show_help(cp0_kbd_mode_help(), CP0_KBD_HELP_KEY_MS);
            }
        }
        return;
    default:
        break;
    }

    /* Any other key puts the help card away (and still does its job). */
    if(value == 1) kbd.help = 0;

    if(value == 0) {
        if(kbd.pressed_as[code] != Cp0KeyNone) {
            cp0_io_key(kbd.pressed_as[code], false);
            kbd.pressed_as[code] = Cp0KeyNone;
        }
        return;
    }

    if(kbd.ctrl && code == KEY_Q) {
        if(value == 1) cp0_io_request_quit();
        return;
    }

    if(kbd.mode != Cp0KbdModeNavigate) {
        cp0_kbd_text_key(code, builtin);
        return;
    }

    if(value == 2) return; /* autorepeat: Flipper's input service makes its own */
    Cp0Key key = cp0_keymap_button(code);
    if(key != Cp0KeyNone && kbd.pressed_as[code] == Cp0KeyNone) {
        kbd.pressed_as[code] = key;
        cp0_io_key(key, true);
    }
}

void cp0_kbd_type_char(char ch) {
    if(kbd.mode == Cp0KbdModeNavigate || !kbd.actions) return;
    if(ch == '\b') {
        cp0_kbd_push(Cp0KbdActBackspace, 0);
    } else if(ch == '\n' || ch == '\r') {
        cp0_kbd_push(Cp0KbdActEnter, 0);
    } else {
        cp0_kbd_push(Cp0KbdActChar, ch);
    }
}

static uint8_t cp0_kbd_overlay_state(uint32_t now) {
    if(kbd.esc_down && now - kbd.esc_tick >= CP0_KBD_HOLD_SHOW_MS) {
        /* 1..100: progress of the exit hold */
        uint32_t held = now - kbd.esc_tick;
        uint32_t p = held >= CP0_KBD_EXIT_HOLD_MS ? 100 : 1 + held * 99 / CP0_KBD_EXIT_HOLD_MS;
        return (uint8_t)p;
    }
    if(kbd.help && (int32_t)(kbd.help_until - now) > 0) return kbd.help;
    return 0;
}

bool cp0_kbd_tick(void) {
    uint32_t now = furi_get_tick();

    uint8_t request = kbd.help_request;
    if(request) {
        kbd.help_request = 0;
        if(request == 255) {
            if(kbd.help != CP0_KBD_OVERLAY_NAV_HELP) kbd.help = 0;
        } else {
            cp0_kbd_show_help(request, CP0_KBD_TYPE_HELP_MS);
        }
    }

    if(kbd.esc_down && now - kbd.esc_tick >= CP0_KBD_EXIT_HOLD_MS) {
        FURI_LOG_I(TAG, "Esc held %d ms: exit", CP0_KBD_EXIT_HOLD_MS);
        kbd.esc_down = false;
        cp0_io_request_quit();
    }

    /* Hand queued actions to the GUI thread with an OK tap. */
    if(kbd.kick_active && now - kbd.kick_tick > CP0_KBD_KICK_TIMEOUT) {
        kbd.kick_active = false; /* the view never saw it */
    }
    if(kbd.mode != Cp0KbdModeNavigate && !kbd.kick_active && kbd.tap_key == Cp0KeyNone &&
       kbd.tap_count == 0 && kbd.actions && furi_message_queue_get_count(kbd.actions) > 0) {
        kbd.kick_active = true;
        kbd.kick_tick = now;
        cp0_kbd_tap(Cp0KeyOk);
    }

    if(kbd.tap_key == Cp0KeyNone && kbd.tap_count > 0) {
        kbd.tap_key = kbd.taps[kbd.tap_head];
        kbd.tap_head = (kbd.tap_head + 1) % CP0_KBD_TAP_QUEUE;
        kbd.tap_count--;
        kbd.tap_down = true;
        kbd.tap_until = now + CP0_KBD_TAP_MS;
        cp0_io_key(kbd.tap_key, true);
    } else if(kbd.tap_key != Cp0KeyNone && (int32_t)(now - kbd.tap_until) >= 0) {
        if(kbd.tap_down) {
            cp0_io_key(kbd.tap_key, false);
            kbd.tap_down = false;
            kbd.tap_until = now + CP0_KBD_TAP_MS;
        } else {
            kbd.tap_key = Cp0KeyNone;
        }
    }

    uint8_t shown = cp0_kbd_overlay_state(now);
    bool changed = shown != kbd.shown;
    kbd.shown = shown;
    return changed;
}

/* ---- Overlay, drawn into a copy of the Flipper frame -------------------- */

static uint8_t cp0_kbd_u8x8_cb(u8x8_t* u8x8, uint8_t msg, uint8_t arg_int, void* arg_ptr) {
    UNUSED(arg_int);
    UNUSED(arg_ptr);
    static const u8x8_display_info_t info = {
        .chip_enable_level = 0,
        .chip_disable_level = 1,
        .tile_width = 16,
        .tile_height = 8,
        .pixel_width = 128,
        .pixel_height = 64,
    };
    if(msg == U8X8_MSG_DISPLAY_SETUP_MEMORY) {
        u8x8_d_helper_display_setup_memory(u8x8, &info);
        return 1;
    }
    return 0;
}

static void cp0_kbd_draw_card(u8g2_t* u8g2, int x, int y, int w, int h) {
    u8g2_SetDrawColor(u8g2, 0);
    u8g2_DrawBox(u8g2, x, y, w, h);
    u8g2_SetDrawColor(u8g2, 1);
    u8g2_DrawRFrame(u8g2, x, y, w, h, 3);
}

static void cp0_kbd_draw_centered(u8g2_t* u8g2, int y, const char* text) {
    u8g2_DrawStr(u8g2, (128 - u8g2_GetStrWidth(u8g2, text)) / 2, y, text);
}

/* A key cap: a small frame with its letter. */
static void cp0_kbd_draw_cap(u8g2_t* u8g2, int x, int y, const char* label) {
    u8g2_DrawRFrame(u8g2, x, y, 11, 11, 2);
    u8g2_DrawStr(u8g2, x + (12 - u8g2_GetStrWidth(u8g2, label)) / 2, y + 9, label);
}

/* Up/Down/Left/Right as F/X/Z/C (in their places on the keyboard), Enter
 * OK, Space Back, Esc held to exit. */
static void cp0_kbd_draw_nav_help(u8g2_t* u8g2) {
    cp0_kbd_draw_card(u8g2, 1, 1, 126, 62);
    const int cx = 19, cy = 4;
    cp0_kbd_draw_cap(u8g2, cx, cy, "F");
    cp0_kbd_draw_cap(u8g2, cx - 13, cy + 12, "Z");
    cp0_kbd_draw_cap(u8g2, cx + 13, cy + 12, "C");
    cp0_kbd_draw_cap(u8g2, cx, cy + 24, "X");
    u8g2_DrawStr(u8g2, 50, 14, "F X Z C");
    u8g2_DrawStr(u8g2, 88, 14, "Move");
    u8g2_DrawStr(u8g2, 50, 27, "Enter");
    u8g2_DrawStr(u8g2, 88, 27, "OK");
    u8g2_DrawStr(u8g2, 50, 40, "Space");
    u8g2_DrawStr(u8g2, 88, 40, "Back");
    u8g2_DrawHLine(u8g2, 6, 46, 116);
    cp0_kbd_draw_centered(u8g2, 57, "Hold Esc for 5 s to exit");
}

static void cp0_kbd_draw_type_help(u8g2_t* u8g2, bool hex) {
    cp0_kbd_draw_card(u8g2, 1, 1, 126, 62);
    cp0_kbd_draw_centered(u8g2, 10, hex ? "Type 0-9 and A-F" : "Type on the keyboard");
    u8g2_DrawHLine(u8g2, 6, 13, 116);
    static const char* const text_rows[][2] = {
        {"Shift", "capitals"},
        {"Sym+E", "_"},
        {"Bksp", "delete"},
        {"Fn+Z / C", "move cursor"},
        {"Enter", "save"},
        {"Esc", "cancel"},
    };
    int y = 21;
    for(size_t i = hex ? 2 : 0; i < COUNT_OF(text_rows); i++) {
        u8g2_DrawStr(u8g2, 8, y, text_rows[i][0]);
        u8g2_DrawStr(u8g2, 56, y, text_rows[i][1]);
        y += 8;
    }
}

void cp0_kbd_draw_overlay(uint8_t* fb) {
    uint8_t state = kbd.shown;
    if(!state) return;

    static u8g2_t u8g2;
    u8g2_SetupDisplay(&u8g2, cp0_kbd_u8x8_cb, u8x8_cad_empty, u8x8_byte_empty, u8x8_dummy_cb);
    u8g2_SetupBuffer(&u8g2, fb, 8, u8g2_ll_hvline_vertical_top_lsb, U8G2_R0);
    u8g2_SetFont(&u8g2, u8g2_font_haxrcorp4089_tr);
    u8g2_SetFontMode(&u8g2, 1);

    if(state == CP0_KBD_OVERLAY_NAV_HELP) {
        cp0_kbd_draw_nav_help(&u8g2);
        return;
    }
    if(state == CP0_KBD_OVERLAY_TEXT_HELP || state == CP0_KBD_OVERLAY_HEX_HELP) {
        cp0_kbd_draw_type_help(&u8g2, state == CP0_KBD_OVERLAY_HEX_HELP);
        return;
    }

    /* Esc held: progress to the exit */
    const int x = 4, y = 44, w = 120, h = 17;
    cp0_kbd_draw_card(&u8g2, x, y, w, h);
    const char* text = "Keep holding Esc to exit";
    u8g2_DrawStr(&u8g2, x + (w - u8g2_GetStrWidth(&u8g2, text)) / 2, y + 9, text);
    u8g2_DrawFrame(&u8g2, x + 4, y + 11, w - 8, 4);
    u8g2_DrawBox(&u8g2, x + 4, y + 11, (w - 8) * state / 100, 4);
}
