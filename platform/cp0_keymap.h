#pragma once
/* Linux keycode -> Flipper button (navigation) / typed character (text entry). */
#include "cp0_io.h"
#include <linux/input-event-codes.h>
#include <stdint.h>

static inline Cp0Key cp0_keymap_button(int code) {
    switch(code) {
    /* F/X/Z/C sit around the Space key and need no Sym lock. */
    case KEY_UP:
    case KEY_F:
        return Cp0KeyUp;
    case KEY_DOWN:
    case KEY_X:
        return Cp0KeyDown;
    case KEY_LEFT:
    case KEY_Z:
        return Cp0KeyLeft;
    case KEY_RIGHT:
    case KEY_C:
        return Cp0KeyRight;
    case KEY_ENTER:
    case KEY_KPENTER:
        return Cp0KeyOk;
    /* Space is right below Enter. Esc is not Back: short press shows a
     * hint and a 5 s hold exits (cp0_keyboard.c). */
    case KEY_SPACE:
    case KEY_BACKSPACE:
        return Cp0KeyBack;
    default:
        return Cp0KeyNone;
    }
}

/* US layout, which is what the CardputerZero keyboard driver reports. */
static inline uint32_t cp0_keymap_char(int code, bool shift) {
    static const char lower[KEY_SLASH + 1] = {
        [KEY_1] = '1', [KEY_2] = '2', [KEY_3] = '3', [KEY_4] = '4', [KEY_5] = '5',
        [KEY_6] = '6', [KEY_7] = '7', [KEY_8] = '8', [KEY_9] = '9', [KEY_0] = '0',
        [KEY_MINUS] = '-', [KEY_EQUAL] = '=', [KEY_Q] = 'q', [KEY_W] = 'w',
        [KEY_E] = 'e', [KEY_R] = 'r', [KEY_T] = 't', [KEY_Y] = 'y', [KEY_U] = 'u',
        [KEY_I] = 'i', [KEY_O] = 'o', [KEY_P] = 'p', [KEY_LEFTBRACE] = '[',
        [KEY_RIGHTBRACE] = ']', [KEY_A] = 'a', [KEY_S] = 's', [KEY_D] = 'd',
        [KEY_F] = 'f', [KEY_G] = 'g', [KEY_H] = 'h', [KEY_J] = 'j', [KEY_K] = 'k',
        [KEY_L] = 'l', [KEY_SEMICOLON] = ';', [KEY_APOSTROPHE] = '\'', [KEY_GRAVE] = '`',
        [KEY_BACKSLASH] = '\\', [KEY_Z] = 'z', [KEY_X] = 'x', [KEY_C] = 'c',
        [KEY_V] = 'v', [KEY_B] = 'b', [KEY_N] = 'n', [KEY_M] = 'm', [KEY_COMMA] = ',',
        [KEY_DOT] = '.', [KEY_SLASH] = '/',
    };
    static const char upper[KEY_SLASH + 1] = {
        [KEY_1] = '!', [KEY_2] = '@', [KEY_3] = '#', [KEY_4] = '$', [KEY_5] = '%',
        [KEY_6] = '^', [KEY_7] = '&', [KEY_8] = '*', [KEY_9] = '(', [KEY_0] = ')',
        [KEY_MINUS] = '_', [KEY_EQUAL] = '+', [KEY_Q] = 'Q', [KEY_W] = 'W',
        [KEY_E] = 'E', [KEY_R] = 'R', [KEY_T] = 'T', [KEY_Y] = 'Y', [KEY_U] = 'U',
        [KEY_I] = 'I', [KEY_O] = 'O', [KEY_P] = 'P', [KEY_LEFTBRACE] = '{',
        [KEY_RIGHTBRACE] = '}', [KEY_A] = 'A', [KEY_S] = 'S', [KEY_D] = 'D',
        [KEY_F] = 'F', [KEY_G] = 'G', [KEY_H] = 'H', [KEY_J] = 'J', [KEY_K] = 'K',
        [KEY_L] = 'L', [KEY_SEMICOLON] = ':', [KEY_APOSTROPHE] = '"', [KEY_GRAVE] = '~',
        [KEY_BACKSLASH] = '|', [KEY_Z] = 'Z', [KEY_X] = 'X', [KEY_C] = 'C',
        [KEY_V] = 'V', [KEY_B] = 'B', [KEY_N] = 'N', [KEY_M] = 'M', [KEY_COMMA] = '<',
        [KEY_DOT] = '>', [KEY_SLASH] = '?',
    };
    if(code == KEY_SPACE) return ' ';
    if(code == KEY_BACKSPACE) return '\b';
    if(code < 0 || code > KEY_SLASH) return 0;
    return (uint8_t)(shift ? upper[code] : lower[code]);
}
