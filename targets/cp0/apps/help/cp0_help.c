/* Settings > Help: how the CardputerZero keyboard drives PocketRF. */
#include <furi.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/text_box.h>

/* Lines fit the 128 px text box without wrapping. */
static const char cp0_help_text[] = "MENUS AND APPS\n"
                                    "F: up      X: down\n"
                                    "Z: left    C: right\n"
                                    "Fn+F/X/Z/C: arrows\n"
                                    "Enter: OK\n"
                                    "Space: Back\n"
                                    "Hold Esc 5 s: exit\n"
                                    "\n"
                                    "TYPING TEXT / HEX\n"
                                    "Just type: the soft key\n"
                                    "lights up as you type.\n"
                                    "Shift: capitals\n"
                                    "Shift x2: caps lock\n"
                                    "Sym+E: _\n"
                                    "Space: space\n"
                                    "Backspace: delete\n"
                                    "Fn+Z / C: move cursor\n"
                                    "Enter: save\n"
                                    "Esc: cancel";

static bool cp0_help_back(void* context) {
    view_dispatcher_stop(context);
    return true;
}

int32_t cp0_help_app(void* p) {
    UNUSED(p);
    Gui* gui = furi_record_open(RECORD_GUI);
    ViewDispatcher* dispatcher = view_dispatcher_alloc();
    TextBox* text_box = text_box_alloc();
    text_box_set_font(text_box, TextBoxFontText);
    text_box_set_text(text_box, cp0_help_text);

    view_dispatcher_add_view(dispatcher, 0, text_box_get_view(text_box));
    view_dispatcher_set_event_callback_context(dispatcher, dispatcher);
    view_dispatcher_set_navigation_event_callback(dispatcher, cp0_help_back);
    view_dispatcher_attach_to_gui(dispatcher, gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_switch_to_view(dispatcher, 0);
    view_dispatcher_run(dispatcher);

    view_dispatcher_remove_view(dispatcher, 0);
    text_box_free(text_box);
    view_dispatcher_free(dispatcher);
    furi_record_close(RECORD_GUI);
    return 0;
}
