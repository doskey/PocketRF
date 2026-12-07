/* Settings > Language: English or Simplified Chinese for the whole UI. */
#include <furi.h>
#include <gui/gui.h>
#include <gui/view_dispatcher.h>
#include <gui/modules/submenu.h>
#include <cp0_i18n.h>

typedef struct {
    ViewDispatcher* dispatcher;
    Submenu* submenu;
} Cp0Language;

static void cp0_language_select(void* context, uint32_t index) {
    Cp0Language* app = context;
    if(index < Cp0LangCount) cp0_i18n_set((Cp0Lang)index);
    view_dispatcher_stop(app->dispatcher);
}

static bool cp0_language_back(void* context) {
    Cp0Language* app = context;
    view_dispatcher_stop(app->dispatcher);
    return true;
}

int32_t cp0_language_app(void* p) {
    UNUSED(p);
    Cp0Language app;
    Gui* gui = furi_record_open(RECORD_GUI);
    app.dispatcher = view_dispatcher_alloc();
    app.submenu = submenu_alloc();
    /* "Language" is translated; the language names are always shown in
     * their own language, so anyone can find theirs. */
    submenu_set_header(app.submenu, "Language");
    for(int i = 0; i < Cp0LangCount; i++) {
        submenu_add_item(app.submenu, cp0_i18n_name((Cp0Lang)i), i, cp0_language_select, &app);
    }
    submenu_set_selected_item(app.submenu, cp0_i18n_get());

    view_dispatcher_add_view(app.dispatcher, 0, submenu_get_view(app.submenu));
    view_dispatcher_set_event_callback_context(app.dispatcher, &app);
    view_dispatcher_set_navigation_event_callback(app.dispatcher, cp0_language_back);
    view_dispatcher_attach_to_gui(app.dispatcher, gui, ViewDispatcherTypeFullscreen);
    view_dispatcher_switch_to_view(app.dispatcher, 0);
    view_dispatcher_run(app.dispatcher);

    view_dispatcher_remove_view(app.dispatcher, 0);
    submenu_free(app.submenu);
    view_dispatcher_free(app.dispatcher);
    furi_record_close(RECORD_GUI);
    return 0;
}
