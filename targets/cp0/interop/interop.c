/* C0 Linux interoperability screens. The only tag offered to a reader is
 * generated in memory. The radio screen samples signal strength only. */
#include <furi.h>
#include <gui/gui.h>
#include <furi_hal_nfc.h>
#include <furi_hal_subghz.h>
#include <subghz/devices/cc1101_configs.h>
#include <nfc/nfc_listener.h>
#include <nfc/nfc_poller.h>
#include <nfc/protocols/iso14443_3a/iso14443_3a_device_defs.h>
#include <nfc/protocols/iso14443_3a/iso14443_3a_listener_defs.h>
#include <nfc/protocols/iso14443_3a/iso14443_3a_poller_defs.h>
#include <nfc/protocols/iso14443_3a/iso14443_3a_poller.h>
#include <nfc/protocols/mf_ultralight/mf_ultralight_listener_defs.h>
#include <stdatomic.h>
#include <stdio.h>

/* Use only the NTAG213 factory from the pinned firmware. Section GC discards
 * its generic dispatcher, so no other device factory is linked. */
#include <nfc/helpers/nfc_data_generator.c>

const NfcDeviceBase* const nfc_devices[NfcProtocolNum] = {
    [NfcProtocolIso14443_3a] = &nfc_device_iso14443_3a,
    [NfcProtocolMfUltralight] = &nfc_device_mf_ultralight,
};
const NfcPollerBase* const nfc_pollers_api[NfcProtocolNum] = {
    [NfcProtocolIso14443_3a] = &nfc_poller_iso14443_3a,
};
const NfcListenerBase* const nfc_listeners_api[NfcProtocolNum] = {
    [NfcProtocolIso14443_3a] = &nfc_listener_iso14443_3a,
    [NfcProtocolMfUltralight] = &mf_ultralight_listener,
};

typedef struct {
    Gui* gui;
    ViewPort* view;
    FuriMessageQueue* keys;
    FuriMutex* lock;
    const char* title;
    char lines[3][32];
} Screen;

static void draw(Canvas* canvas, void* ctx) {
    Screen* s = ctx;
    furi_mutex_acquire(s->lock, FuriWaitForever);
    canvas_clear(canvas);
    canvas_set_font(canvas, FontPrimary);
    canvas_draw_str(canvas, 3, 12, s->title);
    canvas_draw_line(canvas, 2, 15, 125, 15);
    canvas_set_font(canvas, FontSecondary);
    for(size_t i = 0; i < 3; i++) canvas_draw_str(canvas, 4, 29 + 15 * i, s->lines[i]);
    furi_mutex_release(s->lock);
}

static void input(InputEvent* event, void* ctx) {
    if(event->type == InputTypeShort || (event->key == InputKeyBack && event->type == InputTypeLong))
        furi_message_queue_put(ctx, &event->key, 0);
}

static void open_screen(Screen* s, const char* title) {
    *s = (Screen){.gui = furi_record_open(RECORD_GUI), .view = view_port_alloc(),
        .keys = furi_message_queue_alloc(16, sizeof(InputKey)),
        .lock = furi_mutex_alloc(FuriMutexTypeNormal), .title = title};
    view_port_draw_callback_set(s->view, draw, s);
    view_port_input_callback_set(s->view, input, s->keys);
    gui_add_view_port(s->gui, s->view, GuiLayerFullscreen);
}

static void show(Screen* s, const char* a, const char* b, const char* c) {
    furi_mutex_acquire(s->lock, FuriWaitForever);
    snprintf(s->lines[0], sizeof(s->lines[0]), "%s", a);
    snprintf(s->lines[1], sizeof(s->lines[1]), "%s", b);
    snprintf(s->lines[2], sizeof(s->lines[2]), "%s", c);
    furi_mutex_release(s->lock);
    view_port_update(s->view);
}

static int key(Screen* s, uint32_t timeout) {
    InputKey k;
    return furi_message_queue_get(s->keys, &k, timeout) == FuriStatusOk ? (int)k : -1;
}

static void close_screen(Screen* s) {
    gui_remove_view_port(s->gui, s->view);
    view_port_free(s->view);
    furi_mutex_free(s->lock);
    furi_message_queue_free(s->keys);
    furi_record_close(RECORD_GUI);
}

static void back(Screen* s) {
    while(key(s, FuriWaitForever) != InputKeyBack) {}
}

static NfcCommand detect(NfcGenericEvent event, void* ctx) {
    const Iso14443_3aPollerEvent* status = event.event_data;
    if(status->type != Iso14443_3aPollerEventTypeReady) return NfcCommandContinue;
    atomic_store((atomic_bool*)ctx, true);
    return NfcCommandStop;
}

static void detect_tag(Screen* s) {
    Nfc* nfc = nfc_alloc();
    NfcPoller* p = nfc_poller_alloc(nfc, NfcProtocolIso14443_3a);
    atomic_bool found = false;
    nfc_poller_start(p, detect, &found);
    show(s, "Waiting for Type A", "Present F0 test tag", "Back  Stop");
    while(!atomic_load(&found) && key(s, 50) != InputKeyBack) {}
    nfc_poller_stop(p);
    nfc_poller_free(p);
    nfc_free(nfc);
    if(atomic_load(&found)) {
        show(s, "Type A detected", "Activation OK", "Back  Return");
        back(s);
    }
}

static void offer_tag(Screen* s) {
    NfcDevice* device = nfc_device_alloc();
    nfc_generate_ntag213(device);
    MfUltralightData* data = mf_ultralight_alloc();
    nfc_device_copy_data(device, NfcProtocolMfUltralight, data);
    nfc_device_free(device);
    /* Keep the factory lock control TLV. Append an English NDEF text record. */
    const uint8_t text[] = {3, 15, 0xd1, 1, 11, 'T', 2, 'e', 'n',
                            'C', '0', ' ', 'L', 'i', 'n', 'u', 'x', 0xfe};
    for(size_t i = 0; i < sizeof(text); i++) data->page[5 + (i + 1) / 4].data[(i + 1) % 4] = text[i];
    Nfc* nfc = nfc_alloc();
    NfcListener* listener = nfc_listener_alloc(nfc, NfcProtocolMfUltralight, data);
    mf_ultralight_free(data);
    nfc_listener_start(listener, NULL, NULL);
    show(s, "NTAG213 ready", "NDEF text: C0 Linux", "Read with F0 / Back");
    back(s);
    nfc_listener_stop(listener);
    nfc_listener_free(listener);
    nfc_free(nfc);
}

int32_t c0_nfc_test(void* arg) {
    Screen s;
    open_screen(&s, "C0 Linux  /  NFC");
    if(furi_hal_nfc_is_hal_ready() != FuriHalNfcErrorNone) {
        show(&s, "NFC unavailable", "Check Cap on restart", "Back  Return");
        back(&s);
    } else {
        bool reader = false;
        for(;;) {
            show(&s, reader ? "   Show test tag" : "> Show test tag",
                 reader ? "> Detect Type A" : "   Detect Type A", "OK  Start      Back  Exit");
            int k = key(&s, FuriWaitForever);
            if(k == InputKeyBack) break;
            if(k == InputKeyUp || k == InputKeyDown) reader = !reader;
            if(k == InputKeyOk) {
                if(reader) detect_tag(&s);
                else offer_tag(&s);
            }
        }
    }
    close_screen(&s);
    return 0;
}

int32_t c0_meter_test(void* arg) {
    static const uint32_t hz[] = {433920000, 868350000, 915000000, 315000000};
    Screen s;
    open_screen(&s, "C0 Linux  /  RX");
    if(!cp0_subghz_ready()) {
        show(&s, "CC1101 unavailable", "Check Cap on restart", "Back  Return");
        back(&s);
    } else {
        unsigned band = 0;
        int peak = -200;
        bool tune = true;
        furi_hal_subghz_load_registers(subghz_device_cc1101_preset_ook_650khz_async_regs);
        for(;;) {
            if(tune) {
                furi_hal_subghz_idle();
                furi_hal_subghz_set_frequency_and_path(hz[band]);
                furi_hal_subghz_rx();
                furi_delay_ms(10);
                peak = -200;
                tune = false;
            }
            int level = (int)furi_hal_subghz_get_rssi();
            if(level > peak) peak = level;
            char freq[32], levels[32];
            snprintf(freq, sizeof(freq), "<  %u.%02u MHz  >", hz[band]/1000000, hz[band]/10000%100);
            snprintf(levels, sizeof(levels), "%d dBm   Peak %d", level, peak);
            show(&s, freq, levels, "OK  Reset     Back  Exit");
            int k = key(&s, 50);
            if(k == InputKeyBack) break;
            if(k == InputKeyOk) peak = -200;
            if(k == InputKeyLeft || k == InputKeyRight) {
                band = (band + (k == InputKeyLeft ? COUNT_OF(hz)-1 : 1)) % COUNT_OF(hz);
                tune = true;
            }
        }
        furi_hal_subghz_idle();
        furi_hal_subghz_sleep();
    }
    close_screen(&s);
    return 0;
}
