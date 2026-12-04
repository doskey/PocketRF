"""Verify the compiled registry, then exercise the installed .deb without devices."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

from profile import PLUGINS, PIN

sys.path.insert(0, str(Path('tests').resolve()))
from desktop import environment, frame


def require(ok, message):
    if not ok:
        sys.exit(message)


def audit(build):
    registry = (build/'generated/applications.c').read_text()
    plugins = set(re.findall(r'\.appid = "([^"]+)", \.parent', registry))
    apps = dict(re.findall(r'\.name = "([^"]+)", \.appid = "([^"]+)"', registry))
    require(plugins == PLUGINS, f'Unexpected plugin registry: {plugins ^ PLUGINS}')
    require(set(apps.values()) == set("""
        cli_vcp bt dialogs dolphin desktop gui input loader notification power storage js_app
        subghz nfc infrared gpio u2f hid_ble hid_usb snake_game bt_settings notification_settings
        storage_settings power_settings desktop_settings passport system_settings expansion_settings
        clock_settings about archive
    """.split()), 'Application registry changed')
    require(apps.get('NFC') == 'nfc' and apps.get('Sub-GHz') == 'subghz',
            'Missing official NFC or Sub-GHz apps')
    syms = {l.split()[-1].split('@')[0] for l in subprocess.check_output(
        ['nm',str(build/'filpper')],text=True).splitlines() if l.strip()}
    required = {'linux_loop_notify','nfc_app','subghz_app','nfc_scene_detect_on_enter',
                'nfc_scene_emulate_on_enter','subghz_scene_receiver_on_enter',
                'subghz_scene_frequency_analyzer_on_enter'}
    required.update('cp0_plugin_'+x+'_ep' for x in PLUGINS)
    require(required <= syms, f'Missing native/UI/plugin symbols: {required - syms}')
    forbidden = re.compile(r'vTaskStartScheduler|setitimer|c0_nfc_test|c0_meter_test|bad_usb_app|'
        r'badusb_script|dict_attack|mfkey|mf_classic_|capture_pass|'
        r'cc1101_switch_to_tx|subghz_.*encoder|subghz_scene_(transmitter|read_raw)_on_enter')
    require(not any(forbidden.search(s) for s in syms), 'Unexpected functionality in binary')
    require(not any(re.search(r'bad.?usb|bad_uart|_dict\.nfc|keeloq|mfkey',str(s),re.I)
                    for s in (build/'resources').rglob('*')), 'Unexpected resource')
    print('Firmware', PIN)
    print('Runtime: Linux native Furi')
    print('App/services/settings with names:',len(apps))
    for name, appid in apps.items():
        print(f'  {appid:<24s} {name}')
    print('Plugins:', len(plugins), *sorted(plugins), sep='\n')


def installed():
    resources = '/usr/share/filpperapp/resources'
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        (root/'input.txt').write_text(
            'wait 1800\nshot desktop.pgm\npress ok\nwait 400\nshot menu.pgm\n'
            'press down\nwait 300\nshot nfc.pgm\npress back\nquit\n')
        result = subprocess.run(['/usr/share/APPLaunch/bin/FilpperApp'], cwd=root,
                                env=environment(resources,root),text=True,
                                stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=16)
        require(result.returncode == 0 and 'Furi runtime: Linux' in result.stdout and
                'Startup complete' in result.stdout and 'quit requested' in result.stdout,
                result.stdout)
        require(frame(root,'desktop') != frame(root,'menu') != frame(root,'nfc'),
                'Installed launcher menu check failed')
        sd = root/'home/sd'
        require({f.stem for f in sd.rglob('*.fal')} == PLUGINS, 'SD plugin markers missing')
        from PIL import Image
        Image.open(root/'nfc.pgm').save('build-c0/menu.png')
    print('Guest install, startup, menu navigation and plugin registration passed.')


if sys.argv[1]=='audit':
    audit(Path('build-c0'))
elif sys.argv[1]=='installed':
    installed()
else:
    sys.exit(2)
