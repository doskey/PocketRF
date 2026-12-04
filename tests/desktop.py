"""Exercise the full app via its headless keyboard and framebuffer."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

# Default menu order. Open Settings > LCD and Notifications.
OPEN = """wait 1600
shot desktop.pgm
press ok
wait 300
shot menu.pgm
press up
press up
press ok
press down
press ok
wait 350
"""
BACK = "press back\nwait 400\n"
CLOSE = BACK + "press back\npress back\nwait 350\nquit\n"


def require(condition, reason):
    if not condition:
        raise RuntimeError(reason)


def frame(root, name):
    data = (root / (name + ".pgm")).read_bytes()
    header = b"P5\n128 64\n255\n"
    pixels = data[len(header):]
    require(data.startswith(header) and len(pixels) == 128 * 64 and set(pixels) == {0, 255},
            f"{name} is blank or malformed")
    return pixels


def environment(resources, root):
    # Do not inherit the user's SD directory, peripherals or keyboard script.
    env = {key: val for key, val in os.environ.items() if not key.startswith("FILPPER_")}
    env.update(FILPPER_DISPLAY="headless", FILPPER_LOG_LEVEL="info", FILPPER_SCRIPT="input.txt",
               FILPPER_HOME=str(root / "home"), FILPPER_RESOURCES=resources, FILPPER_BT="0",
               FILPPER_NO_RT="1", FILPPER_CAP_POWER="0", FILPPER_NFC_OVERLAY="0",
               FILPPER_SPI_NFC="/dev/null", FILPPER_SPI_SUBGHZ="/dev/null",
               FILPPER_GPIOCHIP="/dev/null", FILPPER_AUDIO_DEVICE="null")
    return env


def check(binary, resources, runtime, root, lcd_first=False):
    env = environment(resources, root)
    # Without Bluetooth settings the LCD panel is the first item.
    open_panel = OPEN.replace("press down\n", "") if lcd_first else OPEN

    def run(script, launches):
        (root / "input.txt").write_text(script)
        result = subprocess.run([binary], cwd=root, env=env, timeout=25,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                                text=True, errors="replace")
        log = result.stdout
        require(result.returncode == 0 and "Startup complete" in log
                and "Furi runtime: " + runtime in log and "quit requested" in log
                and log.count("Starting LCD and Notifications") == launches
                and log.count("App returned: 0") == launches, log)
        require(frame(root, "desktop") != frame(root, "menu"), "Menu did not open")

    run(open_panel + "shot before.pgm\npress left\nshot changed.pgm\n" + BACK
        + "press ok\nwait 350\nshot reopened.pgm\n" + CLOSE, 2)
    before, changed = frame(root, "before"), frame(root, "changed")
    require(before[:16 * 128] != changed[:16 * 128], "LCD contrast did not change")
    require(frame(root, "reopened") == changed, "Contrast lost when reopening settings")
    sd = root / "home" / "sd"
    require((sd / ".int" / ".notification.settings").stat().st_size > 0,
            "Missing saved settings")
    require(any((sd / "dolphin").iterdir()), "Missing desktop resources")

    # Same home, new process. Verify the value the UI actually loaded from disk.
    run(open_panel + "shot restored.pgm\n" + CLOSE, 1)
    require(frame(root, "restored") == changed, "Contrast lost after restart")
    print(f"{runtime} desktop, loader, settings and restart passed")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as temp:
        check(*sys.argv[1:4], Path(temp), lcd_first=sys.argv[4:] == ["--lcd-first"])
