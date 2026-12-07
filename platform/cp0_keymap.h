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

/* CardputerZero Sym layer: the tca8418_keypad_m5stack driver sends each
 * symbol (blue legend) as a code borrowed from some other key, and its console
 * keymap turns that back into the character. Same table here. Only for the
 * built-in keyboard: on a USB keyboard these codes mean the usual keys. */
static inline char cp0_keymap_sym_char(int code) {
    switch(code) {
    case KEY_LEFTBRACE: return '!'; /* Sym+1 */
    case KEY_RIGHTBRACE: return '@'; /* Sym+2 */
    case KEY_SEMICOLON: return '#'; /* Sym+3 */
    case KEY_APOSTROPHE: return '$'; /* Sym+4 */
    case KEY_GRAVE: return '%'; /* Sym+5 */
    case KEY_BACKSLASH: return '^'; /* Sym+6 */
    case KEY_COMMA: return '&'; /* Sym+7 */
    case KEY_DOT: return '*'; /* Sym+8 */
    case KEY_SLASH: return '('; /* Sym+9 */
    case KEY_MUHENKAN: return ')'; /* Sym+0 */
    case KEY_KPASTERISK: return '~'; /* Sym+Q */
    case KEY_NUMLOCK: return '`'; /* Sym+W */
    case KEY_SCROLLLOCK: return '_'; /* Sym+E */
    case KEY_KP7: return '-'; /* Sym+R */
    case KEY_KP8: return '+'; /* Sym+T */
    case KEY_KP9: return '='; /* Sym+Y */
    case KEY_KPMINUS: return '['; /* Sym+U */
    case KEY_KP4: return ']'; /* Sym+I */
    case KEY_KP5: return '{'; /* Sym+O */
    case KEY_KP6: return '}'; /* Sym+P */
    case KEY_KP1: return ';'; /* Sym+A */
    case KEY_KP2: return ':'; /* Sym+S */
    case KEY_KP3: return '\''; /* Sym+D */
    case KEY_KP0: return '"'; /* Sym+G */
    case KEY_KPDOT: return '<'; /* Sym+H */
    case KEY_ZENKAKUHANKAKU: return '>'; /* Sym+J */
    case KEY_102ND: return '\\'; /* Sym+K */
    case KEY_RO: return '|'; /* Sym+L */
    case KEY_KATAKANA: return ','; /* Sym+V */
    case KEY_HIRAGANA: return '.'; /* Sym+B */
    case KEY_HENKAN: return '/'; /* Sym+N */
    case KEY_KATAKANAHIRAGANA: return '?'; /* Sym+M */
    default: return 0;
    }
}

/* US layout (plain layer of the CardputerZero keyboard, or a USB keyboard). */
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
