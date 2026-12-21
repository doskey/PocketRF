/* Chameleon: look at a Chameleon Ultra/Lite on USB — device info and the 8
 * card slots (HF and LF type of each, which are enabled, nicknames). Read
 * only; PocketRF never writes the Chameleon's flash. Lives in Settings. */
#include <cp0_chameleon.h>
#include <cp0_lf_chameleon.h>
#include <cp0_lf.h>
#include <furi.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/text_box.h>
#include <stdio.h>
#include <string.h>

#define CU_CMD_GET_SLOT_TAG_NICK 1008
#define CU_CMD_GET_BATTERY_INFO  1025
#define CU_SENSE_LF              1
#define CU_SENSE_HF              2
#define CU_TIMEOUT_MS            3000

typedef enum {
    ViewMenu,
    ViewText,
} ViewId;

typedef enum {
    MenuInfo,
    MenuSlots,
} MenuId;

typedef struct {
    ViewDispatcher* dispatcher;
    Submenu* menu;
    TextBox* text;
    FuriString* buf;
} ChameleonApp;

static bool cu_get(uint16_t cmd, const uint8_t* in, size_t in_len, uint8_t* out, size_t* out_len) {
    uint16_t status = 0;
    return cp0_chameleon_cmd(cmd, in, (uint16_t)in_len, &status, out, out_len, CU_TIMEOUT_MS) &&
           status == CHAMELEON_STATUS_SUCCESS;
}

static const char* hf_type_name(uint16_t t) {
    switch(t) {
    case 0:
        return NULL;
    case 1000:
        return "MIFARE Mini";
    case 1001:
        return "MIFARE 1K";
    case 1002:
        return "MIFARE 2K";
    case 1003:
        return "MIFARE 4K";
    case 1100:
        return "NTAG213";
    case 1101:
        return "NTAG215";
    case 1102:
        return "NTAG216";
    case 1103:
        return "Ultralight";
    case 1104:
        return "Ultralight C";
    case 1105:
        return "UL EV1 (UL11)";
    case 1106:
        return "UL EV1 (UL21)";
    case 1107:
        return "NTAG210";
    case 1108:
        return "NTAG212";
    default:
        return "HF tag";
    }
}

static const char* lf_type_name(uint16_t t) {
    switch(t) {
    case 0:
        return NULL;
    case 100:
    case 101:
    case 102:
    case 103:
    case 104:
        return "EM410x";
    case 150:
        return "PAC/Stanley";
    case 170:
        return "Viking";
    case 180:
        return "Jablotron";
    case 200:
        return "HID Prox";
    case 201:
        return "ioProx";
    case 203:
        return "Paradox";
    case 310:
        return "IDTECK";
    default:
        return "LF tag";
    }
}

static void append_info(ChameleonApp* app) {
    FuriString* s = app->buf;
    furi_string_reset(s);

    uint8_t buf[16];
    size_t n = sizeof(buf);
    if(cu_get(CHAMELEON_CMD_GET_APP_VERSION, NULL, 0, buf, &n) && n >= 2) {
        furi_string_cat_printf(s, "Firmware: %u.%u\n", buf[0], buf[1]);
    }
    n = sizeof(buf);
    if(cu_get(CHAMELEON_CMD_GET_DEVICE_MODEL, NULL, 0, buf, &n) && n >= 1) {
        furi_string_cat_printf(s, "Model: %s\n", buf[0] == CHAMELEON_MODEL_LITE ? "Lite" : "Ultra");
    }
    n = sizeof(buf);
    if(cu_get(CU_CMD_GET_BATTERY_INFO, NULL, 0, buf, &n) && n >= 3) {
        uint16_t mv = (uint16_t)((buf[0] << 8) | buf[1]);
        furi_string_cat_printf(s, "Battery: %u%% (%u mV)\n", buf[2], mv);
    }
    uint8_t active = 0;
    n = sizeof(buf);
    if(cu_get(CHAMELEON_CMD_GET_ACTIVE_SLOT, NULL, 0, buf, &n) && n >= 1) {
        active = buf[0];
        furi_string_cat_printf(s, "Active slot: %u\n", active + 1);
    }
    furi_string_cat_printf(s, "\nPocketRF reads the\nChameleon; it never\nwrites its slots.");

    text_box_set_text(app->text, furi_string_get_cstr(s));
}

static void append_slots(ChameleonApp* app) {
    FuriString* s = app->buf;
    furi_string_reset(s);

    uint8_t info[64];
    size_t info_n = sizeof(info);
    uint8_t en[32];
    size_t en_n = sizeof(en);
    bool have_info = cu_get(CHAMELEON_CMD_GET_SLOT_INFO, NULL, 0, info, &info_n) && info_n >= 32;
    bool have_en = cu_get(CHAMELEON_CMD_GET_ENABLED_SLOTS, NULL, 0, en, &en_n) && en_n >= 16;

    if(!have_info) {
        furi_string_set(s, "Could not read the\nChameleon's slots.");
        text_box_set_text(app->text, furi_string_get_cstr(s));
        return;
    }

    for(uint8_t slot = 0; slot < 8; slot++) {
        uint16_t hf = (uint16_t)((info[slot * 4] << 8) | info[slot * 4 + 1]);
        uint16_t lf = (uint16_t)((info[slot * 4 + 2] << 8) | info[slot * 4 + 3]);
        bool hf_en = have_en && en[slot * 2];
        bool lf_en = have_en && en[slot * 2 + 1];
        const char* hf_name = hf_type_name(hf);
        const char* lf_name = lf_type_name(lf);

        furi_string_cat_printf(s, "Slot %u", slot + 1);
        /* the slot's HF nickname, if it has one */
        uint8_t req[2] = {slot, CU_SENSE_HF};
        uint8_t nick[36];
        size_t nick_n = sizeof(nick) - 1;
        if(hf_name && cu_get(CU_CMD_GET_SLOT_TAG_NICK, req, sizeof(req), nick, &nick_n) &&
           nick_n > 0) {
            nick[nick_n] = 0;
            furi_string_cat_printf(s, " \"%s\"", (const char*)nick);
        }
        furi_string_cat_printf(s, "\n");
        if(hf_name) {
            furi_string_cat_printf(s, "  HF: %s%s\n", hf_name, hf_en ? "" : " (off)");
        }
        if(lf_name) {
            furi_string_cat_printf(s, "  LF: %s%s\n", lf_name, lf_en ? "" : " (off)");
        }
        if(!hf_name && !lf_name) furi_string_cat_printf(s, "  (empty)\n");
    }

    text_box_set_text(app->text, furi_string_get_cstr(s));
}

static void menu_callback(void* context, uint32_t index) {
    ChameleonApp* app = context;
    text_box_set_font(app->text, TextBoxFontText);
    if(index == MenuInfo) {
        append_info(app);
    } else {
        append_slots(app);
    }
    view_dispatcher_switch_to_view(app->dispatcher, ViewText);
}

static uint32_t to_menu(void* context) {
    UNUSED(context);
    return ViewMenu;
}

static uint32_t exit_app(void* context) {
    UNUSED(context);
    return VIEW_NONE;
}

int32_t cp0_chameleon_app(void* p) {
    UNUSED(p);
    ChameleonApp* app = malloc(sizeof(ChameleonApp));
    memset(app, 0, sizeof(*app));
    app->buf = furi_string_alloc();

    Gui* gui = furi_record_open(RECORD_GUI);
    app->dispatcher = view_dispatcher_alloc();
    app->menu = submenu_alloc();
    app->text = text_box_alloc();

    bool found = cp0_chameleon_acquire();

    submenu_add_item(app->menu, "Device Info", MenuInfo, menu_callback, app);
    submenu_add_item(app->menu, "Slots", MenuSlots, menu_callback, app);

    view_dispatcher_add_view(app->dispatcher, ViewMenu, submenu_get_view(app->menu));
    view_dispatcher_add_view(app->dispatcher, ViewText, text_box_get_view(app->text));
    view_set_previous_callback(submenu_get_view(app->menu), exit_app);
    view_set_previous_callback(text_box_get_view(app->text), to_menu);
    view_dispatcher_set_event_callback_context(app->dispatcher, app);
    view_dispatcher_attach_to_gui(app->dispatcher, gui, ViewDispatcherTypeFullscreen);

    if(!found) {
        text_box_set_font(app->text, TextBoxFontText);
        furi_string_set(
            app->buf,
            "No Chameleon found.\n\nPlug a Chameleon Ultra\nor Lite into the USB-A\nport and open this\nagain.");
        text_box_set_text(app->text, furi_string_get_cstr(app->buf));
        view_dispatcher_switch_to_view(app->dispatcher, ViewText);
    } else {
        view_dispatcher_switch_to_view(app->dispatcher, ViewMenu);
    }

    view_dispatcher_run(app->dispatcher);

    view_dispatcher_remove_view(app->dispatcher, ViewMenu);
    view_dispatcher_remove_view(app->dispatcher, ViewText);
    submenu_free(app->menu);
    text_box_free(app->text);
    view_dispatcher_free(app->dispatcher);
    cp0_lf_release();
    furi_string_free(app->buf);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}
