/* Settings > Cap Pins: which Cap is attached and, for a third-party Cap, the
 * lines it uses. Also the first-start setup ("setup") and the result of the
 * first check of a new third-party configuration ("result"), both started by
 * cp0_cap_app_autostart().
 *
 * Nothing here drives a line: the configuration is saved and PocketRF
 * restarts, and cp0_cap_power_on() checks and powers the Cap on the way up.
 */
#include <furi.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <gui/modules/dialog_ex.h>
#include <gui/modules/variable_item_list.h>
#include <gui/modules/text_box.h>
#include <loader/loader.h>

#include <cp0_cap.h>
#include <cp0_cap_config.h>
#include <cp0_platform.h>

#include <stdio.h>
#include <string.h>

#define TAG "Cp0CapApp"

typedef enum {
    ViewMenu,
    ViewDialog,
    ViewForm,
    ViewText,
} CapView;

typedef enum {
    MenuStatus,
    MenuOfficial,
    MenuCustom,
    MenuNone,
    MenuLfReader,
    MenuNrf24Cc1101,
} CapMenu;

typedef enum {
    DialogWarning, /* third-party Cap: 3.3 V logic, damage */
    DialogSave, /* save and restart? */
    DialogError, /* configuration check failed */
    Dialog5v, /* turn the 5 V output on? */
    DialogSafeMode, /* last start stopped during the Cap check */
    DialogLfShared, /* 125 kHz reader on a line the Cap also uses: sure? */
    DialogLfOn, /* 125 kHz UART reader: 3.3 V TX, save? */
    DialogLfOff, /* turn the 125 kHz UART reader off? */
} CapDialog;

typedef enum {
    EventFormSave = 100,
    Event5vOn,
    EventLfSave,
} CapEvent;

typedef enum {
    ItemSubghz,
    ItemSubghzCs,
    ItemGdo0,
    ItemAntenna,
    ItemAntSw0,
    ItemAntSw1,
    ItemBand315,
    ItemBand433,
    ItemBand868,
    ItemNfc,
    ItemNfcIrq,
    ItemPower,
    ItemPowerLevel,
    Item5v,
    ItemOtherCs,
    ItemIbutton,
    ItemLfRx, /* only in the 125 kHz reader form */
    ItemSave,
} CapItem;

#define MAX_CHOICES 8

typedef struct {
    int8_t lines[MAX_CHOICES];
    uint8_t count;
} PinChoices;

typedef struct {
    ViewDispatcher* dispatcher;
    Submenu* menu;
    DialogEx* dialog;
    VariableItemList* form;
    TextBox* text;
    FuriString* text_buf;
    char dialog_text[128];

    bool setup; /* first-start setup */
    bool result; /* show the check result, then leave */
    bool lf_form; /* the form shows the 125 kHz reader line */
    uint32_t save_row; /* list index of "Check and save" in the form */
    CapView view;
    CapDialog dialog_kind;
    Cp0CapConfig edit; /* what the user is building */
    PinChoices choices[ItemSave];
    VariableItem* items[ItemSave];
} CapApp;

/* ---- texts ---- */

static const char* const on_off[] = {"Off", "On"};
static const char* const antenna_names[] = {"None", "Official", "Custom"};
static const char* const band_levels[] = {"0/0", "1/0", "0/1", "1/1"}; /* SW0/SW1 */
static const char* const power_levels[] = {"Low", "High"};

/* "G15/P14": the SoC line and its EXT header pin, so a Cap labelled for
 * another board (Cardputer-Adv "G13" = C0 G14) can be matched by position. */
static const char* pin_label(int8_t pin, char* buf, size_t size) {
    const int ext = cp0_cap_ext_pin(pin);
    if(ext <= 0) return cp0_cap_pin_name(pin);
    snprintf(buf, size, "%s/P%d", cp0_cap_pin_name(pin), ext);
    return buf;
}

static const char* radio_line(bool subghz, Cp0CapRadioResult r) {
    switch(r) {
    case Cp0CapRadioOk:
        return subghz ? "Sub-GHz: OK" : "NFC: OK";
    case Cp0CapRadioFailed:
        return subghz ? "Sub-GHz: no CC1101 found" : "NFC: no ST25R3916 found";
    case Cp0CapRadioBlocked:
        return subghz ? "Sub-GHz: not started" : "NFC: not started";
    default:
        return subghz ? "Sub-GHz: off" : "NFC: off";
    }
}

static const char* profile_line(Cp0CapProfile p) {
    switch(p) {
    case Cp0CapProfileOfficial:
        return "Cap: official CC1101";
    case Cp0CapProfileCustom:
        return "Cap: third-party";
    case Cp0CapProfileNone:
        return "Cap: none";
    default:
        return "Cap: not set up";
    }
}

static void status_text(CapApp* app) {
    const Cp0CapConfig* c = cp0_cap_active();
    const Cp0CapReport* r = cp0_cap_report();
    FuriString* t = app->text_buf;
    furi_string_set(t, profile_line(c->profile));
    furi_string_cat(t, "\n");
    if(c->profile == Cp0CapProfileOfficial || c->profile == Cp0CapProfileCustom) {
        if(r->safe_mode) {
            furi_string_cat(t, "Last check stopped.\nCap left off.\n");
        }
        furi_string_cat_printf(t, "%s\n%s\n", radio_line(true, r->subghz), radio_line(false, r->nfc));
        if(r->subghz == Cp0CapRadioFailed) {
            if(r->subghz_id_read) {
                furi_string_cat_printf(
                    t, "CC1101 ID: %02X %02X\n", r->subghz_part, r->subghz_version);
            }
            if(r->subghz_step == Cp0CapSubghzStepId) {
                furi_string_cat(t, "No chip ID: check\nCS, MISO, power.\n");
            } else if(
                r->subghz_step == Cp0CapSubghzStepGdo0Low ||
                r->subghz_step == Cp0CapSubghzStepGdo0High) {
                furi_string_cat(t, "Chip found, GDO0\nline not working.\n");
            }
        }
        if(r->held_pin >= 0) {
            furi_string_cat_printf(
                t,
                r->held_busy ? "G%d is in use\nby the system.\n" :
                r->held_high ? "G%d is held high\nby the board.\n" :
                               "G%d is held low\nby the board.\n",
                r->held_pin);
        }
        if(r->overlay_stale) {
            furi_string_cat(t, "G22: NFC chip select\nuntil C0 restarts.\n");
        }
    }
    char b1[16], b2[16];
    if(c->profile == Cp0CapProfileCustom) {
        furi_string_cat(t, "\nPINS\n");
        furi_string_cat(t, "P = EXT pin\n");
        if(c->subghz) {
            furi_string_cat_printf(t, "CC1101 CS: %s\n", pin_label(c->subghz_cs, b1, sizeof(b1)));
            furi_string_cat_printf(t, "GDO0: %s\n", pin_label(c->subghz_gdo0, b1, sizeof(b1)));
            if(c->antenna != Cp0CapAntennaNone) {
                furi_string_cat_printf(t, "Switch SW0: %s\n", pin_label(c->ant_sw0, b1, sizeof(b1)));
                furi_string_cat_printf(t, "Switch SW1: %s\n", pin_label(c->ant_sw1, b1, sizeof(b1)));
            }
        }
        if(c->nfc) {
            furi_string_cat_printf(t, "NFC CS: %s\n", pin_label(CP0_CAP_NFC_CS_LINE, b1, sizeof(b1)));
            furi_string_cat_printf(t, "NFC IRQ: %s\n", pin_label(c->nfc_irq, b1, sizeof(b1)));
        }
        furi_string_cat_printf(t, "Power pin: %s\n", pin_label(c->power_pin, b1, sizeof(b1)));
        if(c->other_cs >= 0) {
            furi_string_cat_printf(t, "Other CS (high): %s\n", pin_label(c->other_cs, b2, sizeof(b2)));
        }
        furi_string_cat(t, c->ext_5v ? "5V output: On\n" : "5V output: Off\n");
    }
    if(c->ibutton >= 0) furi_string_cat_printf(t, "iButton: %s\n", cp0_cap_pin_name(c->ibutton));
    if(c->lf_uart_rx >= 0) {
        furi_string_cat_printf(t, "125 kHz reader: %s\n", cp0_cap_pin_name(c->lf_uart_rx));
    }
    text_box_set_text(app->text, furi_string_get_cstr(t));
}

static const char* check_message(Cp0CapCheck check, char* buf, size_t size) {
    switch(check.error) {
    case Cp0CapErrorLogicLevel:
        return "The board must use\n3.3V logic.";
    case Cp0CapErrorPinUsedTwice:
        snprintf(buf, size, "%s is used twice.", cp0_cap_pin_name(check.pin));
        return buf;
    case Cp0CapErrorPinNotAllowed:
        snprintf(buf, size, "%s is not allowed.", cp0_cap_pin_name(check.pin));
        return buf;
    case Cp0CapErrorNfcCsTaken:
        return "G22 is the NFC\nchip select.";
    case Cp0CapErrorSubghzPins:
        return "Sub-GHz needs\nCS and GDO0.";
    case Cp0CapErrorNfcIrq:
        return "NFC needs an\nIRQ pin.";
    case Cp0CapErrorAntennaPins:
        return "Set the antenna\nswitch pins.";
    case Cp0CapErrorGdo2NeedsSubghz:
        return "GDO2 needs Sub-GHz.";
    default:
        return "";
    }
}

/* ---- views ---- */

static void show(CapApp* app, CapView view) {
    app->view = view;
    view_dispatcher_switch_to_view(app->dispatcher, view);
}

static void dialog_callback(DialogExResult result, void* context);

static void show_dialog(
    CapApp* app,
    CapDialog kind,
    const char* header,
    const char* text,
    const char* left,
    const char* right) {
    app->dialog_kind = kind;
    dialog_ex_reset(app->dialog);
    dialog_ex_set_context(app->dialog, app);
    dialog_ex_set_result_callback(app->dialog, dialog_callback);
    dialog_ex_set_header(app->dialog, header, 64, 2, AlignCenter, AlignTop);
    strlcpy(app->dialog_text, text, sizeof(app->dialog_text));
    dialog_ex_set_text(app->dialog, app->dialog_text, 64, 16, AlignCenter, AlignTop);
    if(left) dialog_ex_set_left_button_text(app->dialog, left);
    if(right) dialog_ex_set_right_button_text(app->dialog, right);
    show(app, ViewDialog);
}

static void save_and_restart(CapApp* app) {
    app->edit.state = app->edit.profile == Cp0CapProfileCustom ? Cp0CapStateUnverified :
                                                                 Cp0CapStateProbed;
    if(!cp0_cap_save(&app->edit)) {
        show_dialog(app, DialogError, "Not saved", "Could not write\nthe Cap settings.", "Back", NULL);
        return;
    }
    FURI_LOG_I(TAG, "Cap configuration saved, restarting");
    cp0_platform_restart();
}

static void ask_save(CapApp* app) {
    show_dialog(
        app,
        DialogSave,
        "Save and restart?",
        "PocketRF restarts\nand checks the Cap.",
        "Back",
        "Save");
}

/* The reader is not part of the Cap: only its line changes, the Cap keeps
 * its configuration and check state. app->edit holds the active
 * configuration with the new line (see lf_form_build). */
static void lf_reader_save(CapApp* app) {
    if(cp0_cap_config_check(&app->edit).error != Cp0CapErrorNone ||
       !cp0_cap_save(&app->edit)) {
        show_dialog(app, DialogError, "Not saved", "Could not write\nthe Cap settings.", "Back", NULL);
        return;
    }
    FURI_LOG_I(TAG, "125 kHz UART reader on %s, restarting", cp0_cap_pin_name(app->edit.lf_uart_rx));
    cp0_platform_restart();
}

static void lf_ask_enable(CapApp* app) {
    char text[96];
    snprintf(
        text,
        sizeof(text),
        "TX to %s, 3.3V only.\n5V boards (RDM6300)\nneed a divider.",
        cp0_cap_pin_name(app->edit.lf_uart_rx));
    show_dialog(app, DialogLfOn, "125 kHz UART reader", text, "Back", "Save");
}

/* ---- form ---- */

static void choices_for(PinChoices* out, Cp0CapRole role, bool optional) {
    out->count = 0;
    if(optional) out->lines[out->count++] = CP0_CAP_PIN_NONE;
    if(role == Cp0CapRoleAntSw1) out->lines[out->count++] = CP0_CAP_PIN_GDO2;
    for(size_t i = 0; i < cp0_cap_selectable_lines_count && out->count < MAX_CHOICES; i++) {
        if(cp0_cap_line_allowed(role, cp0_cap_selectable_lines[i]))
            out->lines[out->count++] = cp0_cap_selectable_lines[i];
    }
}

static uint8_t choice_index(const PinChoices* c, int8_t line) {
    for(uint8_t i = 0; i < c->count; i++) {
        if(c->lines[i] == line) return i;
    }
    return 0;
}

static int8_t* item_pin(CapApp* app, CapItem item) {
    switch(item) {
    case ItemSubghzCs:
        return &app->edit.subghz_cs;
    case ItemGdo0:
        return &app->edit.subghz_gdo0;
    case ItemAntSw0:
        return &app->edit.ant_sw0;
    case ItemAntSw1:
        return &app->edit.ant_sw1;
    case ItemNfcIrq:
        return &app->edit.nfc_irq;
    case ItemPower:
        return &app->edit.power_pin;
    case ItemOtherCs:
        return &app->edit.other_cs;
    case ItemIbutton:
        return &app->edit.ibutton;
    case ItemLfRx:
        return &app->edit.lf_uart_rx;
    default:
        return NULL;
    }
}

static void item_changed(VariableItem* item) {
    CapApp* app = variable_item_get_context(item);
    uint8_t index = variable_item_get_current_value_index(item);
    CapItem which = ItemSave;
    for(int i = 0; i < ItemSave; i++) {
        if(app->items[i] == item) which = (CapItem)i;
    }
    int8_t* pin = item_pin(app, which);
    if(pin) {
        *pin = app->choices[which].lines[index];
        char buf[16];
        variable_item_set_current_value_text(item, pin_label(*pin, buf, sizeof(buf)));
        return;
    }
    switch(which) {
    case ItemSubghz:
        app->edit.subghz = index;
        variable_item_set_current_value_text(item, on_off[index]);
        break;
    case ItemNfc:
        app->edit.nfc = index;
        variable_item_set_current_value_text(item, on_off[index]);
        break;
    case ItemAntenna:
        app->edit.antenna = (Cp0CapAntenna)index;
        if(app->edit.antenna == Cp0CapAntennaOfficial) {
            /* the official Cap's switch: SW0 line + GDO2, fixed band table */
            Cp0CapConfig official;
            cp0_cap_config_defaults(&official, Cp0CapProfileOfficial);
            app->edit.ant_sw1 = CP0_CAP_PIN_GDO2;
            memcpy(app->edit.ant_band, official.ant_band, sizeof(official.ant_band));
            variable_item_set_current_value_index(
                app->items[ItemAntSw1], choice_index(&app->choices[ItemAntSw1], CP0_CAP_PIN_GDO2));
            variable_item_set_current_value_text(app->items[ItemAntSw1], "GDO2");
            for(int b = 0; b < Cp0CapBandCount; b++) {
                variable_item_set_current_value_index(app->items[ItemBand315 + b], app->edit.ant_band[b]);
                variable_item_set_current_value_text(
                    app->items[ItemBand315 + b], band_levels[app->edit.ant_band[b]]);
            }
        }
        variable_item_set_current_value_text(item, antenna_names[index]);
        break;
    case ItemBand315:
    case ItemBand433:
    case ItemBand868:
        app->edit.ant_band[which - ItemBand315] = index;
        variable_item_set_current_value_text(item, band_levels[index]);
        break;
    case ItemPowerLevel:
        app->edit.power_active_high = index;
        variable_item_set_current_value_text(item, power_levels[index]);
        break;
    case Item5v:
        if(index && !app->edit.ext_5v) {
            /* ask first; the dialog sets it */
            variable_item_set_current_value_index(item, 0);
            view_dispatcher_send_custom_event(app->dispatcher, Event5vOn);
        } else {
            app->edit.ext_5v = index;
            variable_item_set_current_value_text(item, on_off[index]);
        }
        break;
    default:
        break;
    }
}

static void form_enter(void* context, uint32_t index) {
    CapApp* app = context;
    if(app->lf_form) {
        if(index == 1) view_dispatcher_send_custom_event(app->dispatcher, EventLfSave);
    } else if(index == app->save_row) {
        view_dispatcher_send_custom_event(app->dispatcher, EventFormSave);
    }
}

static VariableItem* add_values(
    CapApp* app,
    CapItem which,
    const char* label,
    const char* const* names,
    uint8_t count,
    uint8_t current) {
    VariableItem* item = variable_item_list_add(app->form, label, count, item_changed, app);
    variable_item_set_current_value_index(item, current);
    variable_item_set_current_value_text(item, names[current]);
    app->items[which] = item;
    return item;
}

static VariableItem*
    add_pin(CapApp* app, CapItem which, const char* label, Cp0CapRole role, bool optional) {
    PinChoices* c = &app->choices[which];
    choices_for(c, role, optional);
    int8_t* pin = item_pin(app, which);
    uint8_t current = choice_index(c, *pin);
    *pin = c->lines[current];
    VariableItem* item = variable_item_list_add(app->form, label, c->count, item_changed, app);
    variable_item_set_current_value_index(item, current);
    char buf[16];
    variable_item_set_current_value_text(item, pin_label(*pin, buf, sizeof(buf)));
    app->items[which] = item;
    return item;
}

/* 125 kHz UART reader: any selectable line, also one the Cap uses (the
 * reader's TX drives it, PocketRF only listens; saving warns first). */
static void lf_form_build(CapApp* app) {
    app->lf_form = true;
    app->edit = *cp0_cap_active();
    if(app->edit.profile == Cp0CapProfileUnset) {
        int8_t line = app->edit.lf_uart_rx;
        cp0_cap_config_defaults(&app->edit, Cp0CapProfileNone);
        app->edit.lf_uart_rx = line;
    }
    variable_item_list_reset(app->form);
    PinChoices* c = &app->choices[ItemLfRx];
    c->count = 0;
    c->lines[c->count++] = CP0_CAP_PIN_NONE;
    for(size_t i = 0; i < cp0_cap_selectable_lines_count && c->count < MAX_CHOICES; i++) {
        c->lines[c->count++] = cp0_cap_selectable_lines[i];
    }
    uint8_t current = choice_index(c, app->edit.lf_uart_rx);
    app->edit.lf_uart_rx = c->lines[current];
    VariableItem* item = variable_item_list_add(app->form, "Reader TX pin", c->count, item_changed, app);
    variable_item_set_current_value_index(item, current);
    variable_item_set_current_value_text(item, cp0_cap_pin_name(app->edit.lf_uart_rx));
    app->items[ItemLfRx] = item;
    variable_item_list_add(app->form, "Save", 0, NULL, app);
    variable_item_list_set_enter_callback(app->form, form_enter, app);
    variable_item_list_set_selected_item(app->form, 0);
}

static void form_build(CapApp* app) {
    Cp0CapConfig* e = &app->edit;
    app->lf_form = false;
    variable_item_list_reset(app->form);
    add_values(app, ItemSubghz, "Sub-GHz", on_off, 2, e->subghz);
    add_pin(app, ItemSubghzCs, "CC1101 CS", Cp0CapRoleSubghzCs, false);
    add_pin(app, ItemGdo0, "GDO0", Cp0CapRoleGdo0, false);
    add_values(app, ItemAntenna, "Antenna", antenna_names, 3, e->antenna);
    add_pin(app, ItemAntSw0, "Switch SW0", Cp0CapRoleAntSw0, true);
    add_pin(app, ItemAntSw1, "Switch SW1", Cp0CapRoleAntSw1, true);
    add_values(app, ItemBand315, "315 SW0/1", band_levels, 4, e->ant_band[Cp0CapBand315] & 3);
    add_values(app, ItemBand433, "433 SW0/1", band_levels, 4, e->ant_band[Cp0CapBand433] & 3);
    add_values(app, ItemBand868, "868 SW0/1", band_levels, 4, e->ant_band[Cp0CapBand868] & 3);
    add_values(app, ItemNfc, "NFC (CS G22)", on_off, 2, e->nfc);
    add_pin(app, ItemNfcIrq, "NFC IRQ", Cp0CapRoleNfcIrq, false);
    add_pin(app, ItemPower, "Power pin", Cp0CapRolePower, true);
    add_values(app, ItemPowerLevel, "Power on =", power_levels, 2, e->power_active_high);
    add_values(app, Item5v, "5V output", on_off, 2, e->ext_5v);
    add_pin(app, ItemOtherCs, "Other CS", Cp0CapRoleOtherCs, true);
    add_pin(app, ItemIbutton, "iButton", Cp0CapRoleIbutton, true);
    /* rows are not CapItem values (ItemLfRx is not in this form): count them */
    app->save_row = 0;
    for(int i = 0; i < ItemSave; i++) {
        if(i != ItemLfRx) app->save_row++;
    }
    variable_item_list_add(app->form, "Check and save", 0, NULL, app);
    variable_item_list_set_enter_callback(app->form, form_enter, app);
    variable_item_list_set_selected_item(app->form, 0);
}

static void start_custom(CapApp* app) {
    const Cp0CapConfig* active = cp0_cap_active();
    if(active->profile == Cp0CapProfileCustom) {
        app->edit = *active;
    } else {
        cp0_cap_config_defaults(&app->edit, Cp0CapProfileCustom);
        app->edit.lf_uart_rx = active->lf_uart_rx;
    }
    show_dialog(
        app,
        DialogWarning,
        "Third-party Cap",
        "3.3V logic only. Wrong\npins can damage it.\nIs it 3.3V logic?",
        "Back",
        "Yes");
}

/* ---- events ---- */

static void dialog_callback(DialogExResult result, void* context) {
    CapApp* app = context;
    const bool yes = result == DialogExResultRight;
    switch(app->dialog_kind) {
    case DialogWarning:
        if(yes) {
            app->edit.logic_3v3 = true;
            form_build(app);
            show(app, ViewForm);
        } else {
            show(app, ViewMenu);
        }
        break;
    case DialogSave:
        if(yes) {
            save_and_restart(app);
        } else {
            show(app, !app->lf_form && app->edit.profile == Cp0CapProfileCustom ? ViewForm : ViewMenu);
        }
        break;
    case DialogError:
        show(app, app->lf_form || app->edit.profile == Cp0CapProfileCustom ? ViewForm : ViewMenu);
        break;
    case Dialog5v:
        if(yes) {
            app->edit.ext_5v = true;
            variable_item_set_current_value_index(app->items[Item5v], 1);
            variable_item_set_current_value_text(app->items[Item5v], on_off[1]);
        }
        show(app, ViewForm);
        break;
    case DialogSafeMode:
        show(app, ViewMenu);
        break;
    case DialogLfShared:
        if(yes) {
            lf_ask_enable(app);
        } else {
            show(app, ViewForm);
        }
        break;
    case DialogLfOn:
    case DialogLfOff:
        if(yes) {
            lf_reader_save(app);
        } else {
            show(app, ViewForm);
        }
        break;
    }
}

static void menu_callback(void* context, uint32_t index) {
    CapApp* app = context;
    switch((CapMenu)index) {
    case MenuStatus:
        status_text(app);
        show(app, ViewText);
        break;
    case MenuOfficial:
        /* the 125 kHz reader is not part of the Cap: it keeps its line */
        app->lf_form = false;
        cp0_cap_config_defaults(&app->edit, Cp0CapProfileOfficial);
        app->edit.lf_uart_rx = cp0_cap_active()->lf_uart_rx;
        ask_save(app);
        break;
    case MenuNone:
        app->lf_form = false;
        cp0_cap_config_defaults(&app->edit, Cp0CapProfileNone);
        app->edit.lf_uart_rx = cp0_cap_active()->lf_uart_rx;
        ask_save(app);
        break;
    case MenuCustom:
        start_custom(app);
        break;
    case MenuLfReader:
        lf_form_build(app);
        show(app, ViewForm);
        break;
    case MenuNrf24Cc1101: {
        /* a third-party preset: shown in the form, saved after the check */
        const int8_t lf = cp0_cap_active()->lf_uart_rx;
        cp0_cap_config_nrf24_cc1101(&app->edit);
        app->edit.lf_uart_rx = lf;
        /* a fixed wiring: save right away (the form stays reachable under
         * Third-party Cap). A long form with Save at the bottom was left
         * without saving by the first tester. */
        form_build(app);
        show_dialog(
            app,
            DialogSave,
            "NRF24+CC1101 Cap",
            "CS G15, GDO0 G14\n5V output on.\nSave and restart?",
            "Back",
            "Save");
        break;
    }
    }
}

static bool custom_event(void* context, uint32_t event) {
    CapApp* app = context;
    if(event == EventFormSave) {
        Cp0CapCheck check = cp0_cap_config_check(&app->edit);
        if(check.error != Cp0CapErrorNone) {
            char buf[64];
            show_dialog(app, DialogError, "Can't save", check_message(check, buf, sizeof(buf)), "Back", NULL);
        } else {
            ask_save(app);
        }
        return true;
    }
    if(event == EventLfSave) {
        if(app->edit.lf_uart_rx == cp0_cap_active()->lf_uart_rx) {
            show(app, ViewMenu); /* nothing changed */
        } else if(app->edit.lf_uart_rx == CP0_CAP_PIN_NONE) {
            show_dialog(
                app,
                DialogLfOff,
                "125 kHz UART reader",
                "Turn it off?\nPocketRF restarts.",
                "Back",
                "Turn off");
        } else if(cp0_cap_config_lf_overlaps(&app->edit)) {
            char text[96];
            snprintf(
                text,
                sizeof(text),
                "%s is also used by\nthe Cap or iButton.\nUse it anyway?",
                cp0_cap_pin_name(app->edit.lf_uart_rx));
            show_dialog(app, DialogLfShared, "Shared pin", text, "Back", "Use it");
        } else {
            lf_ask_enable(app);
        }
        return true;
    }
    if(event == Event5vOn) {
        show_dialog(
            app,
            Dialog5v,
            "5V output on?",
            "3.3V-only parts on\nthe 5V pin will burn.",
            "Cancel",
            "Turn on");
        return true;
    }
    return false;
}

static bool navigation(void* context) {
    CapApp* app = context;
    switch(app->view) {
    case ViewMenu:
        view_dispatcher_stop(app->dispatcher);
        break;
    case ViewText:
        if(app->result) {
            view_dispatcher_stop(app->dispatcher);
        } else {
            show(app, ViewMenu);
        }
        break;
    case ViewForm:
        app->lf_form = false;
        show(app, ViewMenu);
        break;
    case ViewDialog:
        dialog_callback(DialogExResultLeft, app);
        break;
    }
    return true;
}

static void menu_build(CapApp* app) {
    submenu_reset(app->menu);
    submenu_set_header(app->menu, app->setup ? "Which Cap is attached?" : "Cap Pins");
    if(!app->setup) submenu_add_item(app->menu, "Status", MenuStatus, menu_callback, app);
    submenu_add_item(app->menu, "Official CC1101 Cap", MenuOfficial, menu_callback, app);
    submenu_add_item(app->menu, "Third-party Cap", MenuCustom, menu_callback, app);
    submenu_add_item(app->menu, "NRF24+CC1101 Cap", MenuNrf24Cc1101, menu_callback, app);
    submenu_add_item(app->menu, "No Cap", MenuNone, menu_callback, app);
    if(!app->setup) {
        submenu_add_item(app->menu, "125 kHz UART reader", MenuLfReader, menu_callback, app);
    }
    /* first start: the official Cap, what PocketRF always assumed */
    submenu_set_selected_item(app->menu, app->setup ? MenuOfficial : MenuStatus);
}

int32_t cp0_cap_app(void* p) {
    const char* args = p;
    CapApp* app = malloc(sizeof(CapApp));
    memset(app, 0, sizeof(*app));
    app->setup = args && strcmp(args, "setup") == 0;
    app->result = args && strcmp(args, "result") == 0;
    cp0_cap_config_defaults(&app->edit, Cp0CapProfileUnset);

    Gui* gui = furi_record_open(RECORD_GUI);
    app->dispatcher = view_dispatcher_alloc();
    app->menu = submenu_alloc();
    app->dialog = dialog_ex_alloc();
    app->form = variable_item_list_alloc();
    app->text = text_box_alloc();
    app->text_buf = furi_string_alloc();
    text_box_set_font(app->text, TextBoxFontText);

    view_dispatcher_add_view(app->dispatcher, ViewMenu, submenu_get_view(app->menu));
    view_dispatcher_add_view(app->dispatcher, ViewDialog, dialog_ex_get_view(app->dialog));
    view_dispatcher_add_view(app->dispatcher, ViewForm, variable_item_list_get_view(app->form));
    view_dispatcher_add_view(app->dispatcher, ViewText, text_box_get_view(app->text));
    view_dispatcher_set_event_callback_context(app->dispatcher, app);
    view_dispatcher_set_custom_event_callback(app->dispatcher, custom_event);
    view_dispatcher_set_navigation_event_callback(app->dispatcher, navigation);
    view_dispatcher_attach_to_gui(app->dispatcher, gui, ViewDispatcherTypeFullscreen);

    menu_build(app);
    if(app->result) {
        status_text(app);
        show(app, ViewText);
    } else if(app->setup && cp0_cap_report()->safe_mode) {
        show_dialog(
            app,
            DialogSafeMode,
            "Cap left off",
            "The last Cap check\ndid not finish.\nCheck the pins.",
            NULL,
            "OK");
    } else {
        show(app, ViewMenu);
    }
    view_dispatcher_run(app->dispatcher);

    for(int v = ViewMenu; v <= ViewText; v++) view_dispatcher_remove_view(app->dispatcher, v);
    submenu_free(app->menu);
    dialog_ex_free(app->dialog);
    variable_item_list_free(app->form);
    text_box_free(app->text);
    furi_string_free(app->text_buf);
    view_dispatcher_free(app->dispatcher);
    furi_record_close(RECORD_GUI);
    free(app);
    return 0;
}

/* Called once services run (platform/main.c): ask which Cap is attached on
 * the first start, show the result of a new third-party configuration's
 * first check. */
void cp0_cap_app_autostart(void) {
    const Cp0CapReport* r = cp0_cap_report();
    const char* args = NULL;
    if(cp0_cap_needs_setup()) {
        args = "setup";
    } else if(r->fresh && r->done) {
        args = "result";
    }
    if(!args) return;
    Loader* loader = furi_record_open(RECORD_LOADER);
    loader_start_detached_with_gui_error(loader, "cp0_cap", args);
    furi_record_close(RECORD_LOADER);
}
