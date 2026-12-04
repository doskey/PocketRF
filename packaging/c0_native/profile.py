"""Apply the C0 public NFC and receive-only profile to a disposable source export."""
from pathlib import Path
import re

PIN = '9e810dc399e027e48ce07751df72168abbb19065'
PLUGINS = set("""
cli_buzzer cli_hello_world cli_ir cli_neofetch cli_onewire cli_subshell_demo
js_event_loop js_gpio js_gui js_gui__button_menu js_gui__button_panel js_gui__byte_input
js_gui__dialog js_gui__empty_screen js_gui__file_picker js_gui__icon js_gui__loading
js_gui__menu js_gui__submenu js_gui__text_box js_gui__text_input js_gui__vi_list
js_gui__widget js_math js_notification js_serial js_storage ndef_ul_parser
""".split())
PROTOCOLS = {'Iso14443_3a', 'Iso14443_3b', 'Iso15693_3', 'St25tb', 'MfUltralight'}
DIRS = {'iso14443_3a', 'iso14443_3b', 'iso15693_3', 'st25tb', 'mf_ultralight'}
MAIN = Path('upstream/applications/main')
LIB = Path('upstream/lib')


def edit(p, old, new, count=1):
    txt = p.read_text()
    if txt.count(old) != count:
        raise RuntimeError(f'Source changed at {p}: {old[:60]!r}')
    p.write_text(txt.replace(old, new))


def between(p, start, end, new):
    txt = p.read_text()
    i = txt.index(start)
    j = txt.index(end, i + len(start))
    edit(p, txt[i:j], new)


def body(p, name, new):
    txt = p.read_text()
    m = re.search(r'\b' + name + r'\([^;{}]*?\)\s*\{.*?^\}', txt, re.S | re.M)
    if m is None:
        raise RuntimeError(f'Missing function {name} in {p}')
    old = m[0]
    edit(p, old, old[:old.index('{') + 1] + '\n    ' + new + '\n}')


def menu(p, labels):
    for label in labels:
        hits = [s for s in re.findall(r'submenu_add_item\([^;]+?\);', p.read_text())
                if '"' + label + '"' in s]
        if len(hits) != 1:
            raise RuntimeError(f'Missing or duplicate {label} in {p}')
        edit(p, hits[0], '')


def scenes(name, allowed):
    # Preserve the enum values used by common upstream code. Disabled scene
    # indices route back to the stock start menu and have no implementation.
    folder = MAIN / name / 'scenes'
    p = folder / (name + '_scene_config.h')
    found = set()
    for scene in re.findall(r'ADD_SCENE\(\w+, (\w+),', p.read_text()):
        if scene in allowed:
            found.add(scene)
        else:
            edit(p, f'ADD_SCENE({name}, {scene},', f'ADD_SCENE({name}, start,')
            (folder / f'{name}_scene_{scene}.c').unlink()
    if found != allowed:
        raise RuntimeError(f'Missing scenes: {allowed - found}')


def protocols(p, names):
    txt = p.read_text()
    for match in re.finditer(r'^    \[NfcProtocol(\w+)\] = [^\n]+', txt, re.M):
        if match[1] not in names:
            edit(p, match[0], '')


def nfc():
    root = MAIN / 'nfc'
    lib = LIB / 'nfc'
    support = root / 'helpers/protocol_support'
    scenes('nfc', set("""
        start file_select saved_menu save_name save_success delete delete_success
        restore_original_confirm restore_original detect read info more_info supported_card
        select_protocol read_success read_menu emulate retry_confirm exit_confirm save_confirm
        set_type generate_info
    """.split()))
    menu(root/'scenes/nfc_scene_start.c', ['Extract MF Keys', 'Extra Actions', 'Debug'])
    app = root/'nfc_app.c'
    between(app, '    // Dict attack\n    instance->dict_attack',
            '    instance->iso14443_3a_edit_data =', '')
    between(app, '    // Dict attack\n    view_dispatcher_remove_view', '    // View Dispatcher', '')
    for field, func in [('mfc_key_cache','mf_classic_key_cache'), ('felica_auth','felica_auth'),
                        ('slix_unlock','slix_unlock')]:
        edit(app, f'instance->{field} = {func}_alloc();', '')
        edit(app, f'{func}_free(instance->{field});', '')
    # File opens use SavedMenu. No external RPC emulation or credential parsers.
    between(app, '    NfcProtocol prot = nfc_device_get_protocol(nfc->nfc_device);',
            '    // Load plugins', '    uint32_t scene = NfcSceneSavedMenu;\n')
    edit(app, '    if(!nfc_is_hal_ready())', '    if(p && !strncmp(p, "RPC ", 4)) return 1;\n'
         '    if(!nfc_is_hal_ready())')
    for f in ('mfkey32_logger', 'mf_user_dict', 'mf_classic_key_cache', 'slix_unlock', 'felica_auth'):
        (root/'helpers'/(f+'.c')).unlink()
    for f in ('dict_attack','detect_reader'):
        (root/'views'/(f+'.c')).unlink()
    for base in (support, lib/'protocols'):
        for folder in base.iterdir():
            if folder.is_dir() and folder.name not in DIRS:
                for f in folder.rglob('*.c'):
                    f.unlink()
    protocols(support/'nfc_protocol_support_defs.c', PROTOCOLS)
    for name in ('device','poller','listener'):
        allow = PROTOCOLS if name != 'listener' else {'Iso14443_3a','MfUltralight'}
        protocols(lib/f'protocols/nfc_{name}_defs.c', allow)
    # Skip holes in the original protocol indices, including the legacy file loader.
    p = lib/'nfc_device.c'
    for line in set(re.findall(r'for\([^\n]+?protocol < NfcProtocolNum;.*?\{', p.read_text())):
        edit(p, line, line + '\n            if(!nfc_devices[protocol]) continue;', p.read_text().count(line))
    p = lib/'nfc_scanner.c'
    p.write_text('#include <nfc/protocols/nfc_poller_defs.h>\n'+p.read_text())
    loop = 'for(size_t i = 0; i < NfcProtocolNum; i++) {'
    edit(p, loop, loop + '\n        if(!nfc_pollers_api[i]) continue;', 2)
    # Public tags only. Only a newly generated NTAG can enter listener mode.
    p = root/'scenes/nfc_scene_set_type.c'
    menu(p, ['NFC-A 7-bytes UID', 'NFC-A 4-bytes UID'])
    edit(p, 'size_t i = 0; i < NfcDataGeneratorTypeNum;',
         'size_t i = NfcDataGeneratorTypeNTAG213; i <= NfcDataGeneratorTypeNTAG216;')
    edit(p, 'if(event.event == SubmenuIndexNFCA7)',
         'if(event.event < NfcDataGeneratorTypeNTAG213 || event.event > NfcDataGeneratorTypeNTAG216) return false;\n'
         '        if(event.event == SubmenuIndexNFCA7)')
    p = lib/'helpers/nfc_data_generator.c'
    txt = p.read_text()
    txt, count = re.subn(r'\[NfcDataGeneratorType(?!NTAG21[356]\])\w+\]\s*=\s*\{[^{}]*?\},', '', txt)
    if count == 0:
        raise RuntimeError('Factory table changed')
    p.write_text(txt)
    p = support/'nfc_protocol_support.c'
    menu(p, ['Change UID'])
    between(p, '    // Header submenu items','    // Protocol-dependent menu items', '')
    cond = 'scene_manager_has_previous_scene(instance->scene_manager, NfcSceneGenerateInfo)'
    edit(p, 'else if(nfc_protocol_support_has_feature(protocol, NfcProtocolFeatureEmulateFull))',
         f'else if(protocol == NfcProtocolMfUltralight && {cond})')
    edit(p, 'if(event.event == SubmenuIndexCommonEmulate)',
         f'if(event.event == SubmenuIndexCommonEmulate && {cond})', 2)
    for name in ('iso14443_3a', 'iso15693_3'):
        p = support/name/(name+'.c')
        edit(p, 'NfcProtocolFeatureEmulate' + ('Uid' if name == 'iso14443_3a' else 'Full')
             + ' | NfcProtocolFeatureEditUid', 'NfcProtocolFeatureNone')
    p = support/'mf_ultralight/mf_ultralight.c'
    between(p, '    } else if(mf_ultralight_event->type == MfUltralightPollerEventTypeAuthRequest)',
            '    return NfcCommandContinue;', '    }\n')
    edit(p, 'nfc_unlock_helper_setup_from_state(instance);', '')
    between(p, '            if(data->type == MfUltralightTypeMfulC', '                if(data->pages_read',
            '            {\n')
    for suffix, code in [('enter','return;'), ('event','return false;')]:
        body(p, f'nfc_scene_read_and_saved_menu_on_{suffix}_mf_ultralight', code)
    between(p, '    bool unlocked =', '        furi_string_cat_printf(', '    {\n')
    p = lib/'protocols/mf_ultralight/mf_ultralight_poller.c'
    edit(p, 'instance->mode = instance->mfu_event.data->poller_mode;',
         'instance->mode = MfUltralightPollerModeRead;')
    for func, target in [('auth','ReadPages'), ('auth_ultralight_c','ReadPages'),
                         ('try_default_pass','ReadSuccess'), ('check_mfuc_auth_status','ReadSuccess'),
                         ('request_write_data','ReadFailed'), ('write_pages','ReadFailed')]:
        body(p, 'mf_ultralight_poller_handler_'+func,
             f'instance->state = MfUltralightPollerState{target};\n    return NfcCommandContinue;')
    for p in (root/'resources/nfc/assets').glob('*'):
        if p.name not in {'aid.nfc','country_code.nfc','currency_code.nfc','vendors.nfc'}:
            p.unlink()


def radio():
    root = MAIN/'subghz'
    scenes('subghz', set("""
      start receiver receiver_config receiver_info show_error show_error_sub
      frequency_analyzer region_info radio_settings
    """.split()))
    menu(root/'scenes/subghz_scene_start.c', ['Read RAW', 'Saved', 'Add Manually'])
    p = root/'subghz.c'
    edit(p, 'int32_t subghz_app(void* p) {',
         'int32_t subghz_app(void* p) {\n    if(p && strlen(p)) return 1;')
    between(p, '    // Check argument and run corresponding scene', '    furi_hal_power_suppress_charge_enter();',
            """    view_dispatcher_attach_to_gui(subghz->view_dispatcher, subghz->gui, ViewDispatcherTypeFullscreen);
    furi_string_set(subghz->file_path, SUBGHZ_APP_FOLDER);
    scene_manager_next_scene(subghz->scene_manager, SubGhzSceneStart);

""")
    between(root/'helpers/subghz_txrx.c', '    instance->is_database_loaded =',
            '    subghz_environment_set_protocol_registry(', '    instance->is_database_loaded = false;\n')
    p = root/'scenes/subghz_scene_receiver.c'
    between(p, '    //to use a universal decoder', '    subghz_scene_receiver_update_statusbar', '')
    between(p, '        subghz_protocol_decoder_bin_raw_data_input_rssi(', '        switch(subghz->state_notifications)', '')
    between(p, '            if(subghz_rx_key_state_get(subghz) == SubGhzRxKeyStateAddKey) {',
            '                subghz_rx_key_state_set(subghz, SubGhzRxKeyStateIDLE);', '            {\n')
    p = root/'scenes/subghz_scene_receiver_config.c'
    between(p, '        item = variable_item_list_add(\n            subghz->variable_item_list,\n            "Bin_Raw:",',
            '\n    }', '')
    p = root/'scenes/subghz_scene_receiver_info.c'
    edit(p, 'subghz_txrx_protocol_is_transmittable(subghz->txrx, true)', 'false')
    between(p, '        if(event.event == SubGhzCustomEventViewTransmitterSendStart)',
            'if(event.event == SubGhzCustomEventSceneShowErrorSub)', '        ')
    base = LIB/'subghz/protocols'
    public = ('princeton','intertechno_v3','honeywell_wdb')
    for p in base.glob('*.c'):
        if p.stem in public:
            edit(p, f'.encoder = &subghz_protocol_{p.stem}_encoder', '.encoder = NULL')
        elif p.stem not in ('protocol_items','base'):
            p.unlink()
    between(base/'protocol_items.c', '    &subghz_protocol_', '};',
            ''.join(f'    &subghz_protocol_{d},\n' for d in public))
    for p in (root/'resources/subghz/assets').glob('*'):
        if p.name != 'setting_user.example':
            p.unlink()
    p = Path('targets/cp0/furi_hal/furi_hal_subghz.c')
    for func in ('tx','start_async_tx'):
        body(p, 'furi_hal_subghz_'+func, 'return false;')


def apply():
    # Must run against an export only. The host's Git workspaces stay intact.
    if (Path('.git').exists() or Path('upstream/.git').exists() or
            Path('.c0-source-export').read_text().strip() != PIN):
        raise RuntimeError('Expected a disposable export of the pinned firmware')
    nfc()
    radio()
    for path in Path('upstream/applications/system/js_app/examples/apps/Scripts').glob('*.js'):
        if path.name.startswith('bad') or path.name == 'load_api.js':
            path.unlink()
    edit(Path('scripts/gen_apps.py'), 'and a.requires\n',
         'and a.appid in ' + repr(sorted(PLUGINS)) + '\n            and a.requires\n')
    # Use a separate data root so older SD resources cannot populate this profile.
    edit(Path('targets/cp0/furi_hal/cp0_platform.c'), '"%s/.filpper"', '"%s/.filpper-native"')
    # This copy can only build this application profile.
    p = Path('CMakeLists.txt')
    # Portability patches were applied before the UI sources were filtered.
    edit(p, 'execute_process(COMMAND ${CMAKE_SOURCE_DIR}/scripts/apply_patches.sh RESULT_VARIABLE PATCH_RESULT)',
         'set(PATCH_RESULT 0)')
    between(p, 'set(FILPPER_APPS "', 'execute_process(\n    COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/scripts/gen_apps.py',
            """if(NOT FILPPER_APP_LINUX_FURI OR FILPPER_C0_INTEROP)
    message(FATAL_ERROR "Expected the native official UI profile")
endif()
set(FILPPER_APPS "basic_services,system_apps,settings_apps,archive,subghz,nfc,infrared,gpio,u2f,hid_usb,hid_ble,snake_game")
set(FILPPER_SKIP_APPS "lfrfid,updater_app,updater_start,radio_device_cc1101_ext,bad_usb,ibutton")
set(API_SYMBOLS /dev/null)
set(APP_EXTRA_ARGS)
""")
    if '${UP}/targets/f7/api_symbols.csv' in p.read_text():
        edit(p, '${UP}/targets/f7/api_symbols.csv', '${API_SYMBOLS}', 2)


if __name__ == '__main__':
    apply()
