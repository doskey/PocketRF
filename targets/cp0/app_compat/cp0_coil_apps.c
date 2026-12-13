/* App-pack apps that drive the Flipper's own 125 kHz coil directly (carrier
 * timers, comparator capture): DCF77 transmitters, the RFID metal detector,
 * MagSpoof. The C0 has no coil and an external reader cannot stand in for
 * one, so these apps are installed (Doskey, 2026-12-13) but start into a
 * notice instead of an app that would sit there doing nothing. */
#include <furi.h>
#include <dialogs/dialogs.h>

#include <string.h>

static const char* const coil_apps[] = {
    "dcf77",
    "dcf77_clock_spoof",
    "rfid_metal_detector",
    "magspoof",
};

bool cp0_coil_app(const char* path) {
    const char* base = strrchr(path, '/');
    base = base ? base + 1 : path;
    for(size_t i = 0; i < COUNT_OF(coil_apps); i++) {
        size_t n = strlen(coil_apps[i]);
        if(strncmp(base, coil_apps[i], n) == 0 && strcmp(base + n, ".fap") == 0) return true;
    }
    return false;
}

int32_t cp0_coil_app_notice(void* p) {
    UNUSED(p);
    DialogsApp* dialogs = furi_record_open(RECORD_DIALOGS);
    DialogMessage* message = dialog_message_alloc();
    dialog_message_set_header(message, "No 125 kHz coil", 64, 2, AlignCenter, AlignTop);
    dialog_message_set_text(
        message,
        "This app drives the\nF0's own 125 kHz\ncoil. The C0 has none.",
        64,
        33,
        AlignCenter,
        AlignCenter);
    dialog_message_set_buttons(message, NULL, "OK", NULL);
    dialog_message_show(dialogs, message);
    dialog_message_free(message);
    furi_record_close(RECORD_DIALOGS);
    return 0;
}
