/* PocketRF overlay of Ghost ESP's src/menu.c.
 *
 * Upstream menu.c keeps a hand-copied `struct View` and guards it with
 * _Static_asserts for 32-bit offsets (draw_callback==0, input_callback==4,
 * context==44, sizeof==48). On the CardputerZero (aarch64) pointers are 8
 * bytes, so those offsets are wrong and the asserts fail the build. The copy's
 * field order and types are byte-for-byte identical to the firmware's real
 * struct View (upstream/applications/services/gui/view_i.h, verified), so the
 * compiler already lays it out correctly at 64-bit and the app reads the right
 * fields; only the hard-coded 32-bit assert constants are wrong.
 *
 * We pre-include exactly the headers menu.c pulls in, with _Static_assert
 * still active, so their own static assertions are checked normally. Those
 * headers are include-guarded, so when menu.c re-includes them below (with the
 * macro neutralized) their bodies are skipped. That scopes the neutralization
 * to upstream menu.c's own four View asserts and nothing else. We then re-add
 * the drift guard with checks that hold for any pointer size.
 */
#include "menu.h"
#include "confirmation_view.h"
#include "ghost_esp_ep.h"
#include "settings_def.h"
#include "settings_storage.h"
#include "uart_utils.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <storage/storage.h>
#include <dialogs/dialogs.h>
#include <stddef.h>

#define _Static_assert(cond, msg) /* upstream's are 32-bit; re-added below */
#include <menu.c>
#undef _Static_assert

/* Pointer-size-agnostic re-statement of the same layout guard. */
_Static_assert(
    offsetof(struct View, draw_callback) == 0,
    "struct View layout drifted: re-sync against firmware view_i.h");
_Static_assert(
    offsetof(struct View, input_callback) == sizeof(void*),
    "struct View layout drifted: re-sync against firmware view_i.h");
_Static_assert(
    offsetof(struct View, context) == sizeof(struct View) - sizeof(void*),
    "struct View layout drifted: re-sync against firmware view_i.h");
