#pragma once
/* CardputerZero physical keyboard.
 *
 * Navigation (menus and apps): F/X/Z/C or the arrow keys are Up/Down/Left/Right,
 * Enter is OK, Space (and Backspace) is Back. Esc shows a hint; holding Esc
 * for 5 s leaves PocketRF.
 *
 * Text entry: while a text_input or byte_input view is on screen it puts the
 * keyboard in a typing mode. Keys then become edit actions (characters,
 * Backspace, cursor moves, Shift selection, Enter) that the view applies on the
 * GUI thread. Esc is Back there, since Space types a space.
 *
 * Hand-off to the GUI thread: the keyboard thread queues actions and taps the
 * virtual OK button. The view sees that OK as a "kick" (cp0_kbd_kick_event)
 * and drains the queue with cp0_kbd_take(), so callbacks (validator, result,
 * byte changed) still run on the GUI thread as they do on the Flipper.
 */
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    Cp0KbdModeNavigate,
    Cp0KbdModeText,
    Cp0KbdModeHex,
} Cp0KbdMode;

typedef enum {
    Cp0KbdActChar, /* ch: the typed character, case already applied */
    Cp0KbdActBackspace,
    Cp0KbdActDelete,
    Cp0KbdActLeft,
    Cp0KbdActRight,
    Cp0KbdActHome,
    Cp0KbdActEnd,
    Cp0KbdActSelectAll,
    Cp0KbdActEnter,
    Cp0KbdActRefresh, /* Shift/Caps changed: redraw the soft keyboard */
} Cp0KbdActKind;

typedef struct {
    uint8_t kind; /* Cp0KbdActKind */
    bool shift; /* Shift held: extend the selection on moves */
    char ch;
} Cp0KbdAction;

/** Views call this from their enter (typing mode) and exit (navigate) callbacks. */
void cp0_kbd_set_mode(Cp0KbdMode mode);

/** True if this OK event is a keyboard kick; the view must then consume it
 *  and drain the queue with cp0_kbd_take(). */
bool cp0_kbd_kick_event(uint8_t input_key, uint8_t input_type);

/** Next queued action, false when the queue is empty. GUI thread. */
bool cp0_kbd_take(Cp0KbdAction* action);

/** Letters come out upper case (Shift xor Caps Lock). For the soft keyboard. */
bool cp0_kbd_upper(void);

#ifdef __cplusplus
}
#endif
