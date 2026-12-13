"""Start the installed PocketRF headless in the build VM and walk the menu.

Usage: verify.py <out dir>. Writes <out dir>/menu.png.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

BINARY = '/usr/share/APPLaunch/bin/PocketRF'
RESOURCES = '/usr/share/pocketrf/resources'
SCRIPT = ('wait 2000\nshot desktop.pgm\npress ok\nwait 400\nshot menu.pgm\n'
          'press down\nwait 300\nshot next.pgm\npress back\nwait 300\nquit\n')
HEADER = b'P5\n128 64\n255\n'


def require(ok, message):
    if not ok:
        sys.exit(message)


def frame(root, name):
    data = (root/(name + '.pgm')).read_bytes()
    pixels = data[len(HEADER):]
    require(data.startswith(HEADER) and len(pixels) == 128*64 and len(set(pixels)) > 1,
            f'{name} frame is blank or malformed')
    return pixels


def main(out):
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        (root/'input.txt').write_text(SCRIPT)
        # Fresh data root, no peripherals, no inherited POCKETRF_* settings.
        env = {k: v for k, v in os.environ.items() if not k.startswith('POCKETRF_')}
        env.update(POCKETRF_DISPLAY='headless', POCKETRF_SCRIPT='input.txt', POCKETRF_LOG_LEVEL='info',
                   POCKETRF_HOME=str(root/'home'), POCKETRF_RESOURCES=RESOURCES, POCKETRF_BT='0',
                   POCKETRF_NO_RT='1', POCKETRF_CAP_POWER='0', POCKETRF_CAP_PROFILE='none',
                   POCKETRF_NFC_OVERLAY='0',
                   POCKETRF_SPI_NFC='/dev/null', POCKETRF_SPI_SUBGHZ='/dev/null',
                   POCKETRF_GPIOCHIP='/dev/null', POCKETRF_AUDIO_DEVICE='null', POCKETRF_USB_CLI='0')
        result = subprocess.run([BINARY], cwd=root, env=env, text=True, errors='replace',
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=40)
        log = result.stdout
        (out/'headless.log').write_text(log)
        require(result.returncode == 0 and 'quit requested' in log,
                f'Headless run failed (exit {result.returncode}):\n' + log[-3000:])
        desktop, menu, nxt = (frame(root, n) for n in ('desktop', 'menu', 'next'))
        require(desktop != menu != nxt, 'Menu navigation did not change the screen')
        from PIL import Image
        Image.open(root/'next.pgm').resize((512, 256), Image.NEAREST).save(out/'menu.png')
    print('Installed package: headless start, menu navigation and quit passed.')


if __name__ == '__main__':
    main(Path(sys.argv[1]))
