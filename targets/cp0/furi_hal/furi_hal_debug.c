/* SWD debug port does not exist on CardputerZero; debug flag only affects logging. */
#include <furi_hal_debug.h>

static bool debug_enabled = false;

void furi_hal_debug_enable(void) {
    debug_enabled = true;
}

void furi_hal_debug_disable(void) {
    debug_enabled = false;
}

bool furi_hal_debug_is_gdb_session_active(void) {
    return false;
}
