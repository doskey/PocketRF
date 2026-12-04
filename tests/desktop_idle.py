"""Compare complete app processes, including startup, a 3 s desktop wait and exit."""
import csv
from pathlib import Path
import resource
import subprocess
import sys
import tempfile
import time

from desktop import environment, frame, require


def sample(root, directory, runtime):
    root.mkdir(exist_ok=True)
    env = environment(str(directory / "resources"), root)
    (root / "input.txt").write_text("wait 3000\nshot desktop.pgm\nquit\n")
    (root / "desktop.pgm").unlink(missing_ok=True)
    before = resource.getrusage(resource.RUSAGE_CHILDREN)
    start = time.monotonic()
    result = subprocess.run([directory / "filpper"], cwd=root, env=env, timeout=15,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            text=True, errors="replace")
    wall = time.monotonic() - start
    after = resource.getrusage(resource.RUSAGE_CHILDREN)
    require(result.returncode == 0 and "Startup complete" in result.stdout
            and "Furi runtime: " + runtime in result.stdout
            and "quit requested" in result.stdout, result.stdout)
    frame(root, "desktop")
    cpu = after.ru_utime - before.ru_utime + after.ru_stime - before.ru_stime
    switches = after.ru_nvcsw - before.ru_nvcsw + after.ru_nivcsw - before.ru_nivcsw
    return [runtime, f"{wall * 1000:.3f}", f"{cpu * 1000:.3f}", switches]


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit("Usage: desktop_idle.py FREERTOS_BUILD LINUX_BUILD")
    builds = [("FreeRTOS", Path(sys.argv[1]).resolve()), ("Linux", Path(sys.argv[2]).resolve())]
    writer = csv.writer(sys.stdout, lineterminator="\n")
    writer.writerow(["round", "runtime", "wall_ms", "cpu_ms", "switches"])
    with tempfile.TemporaryDirectory() as tmp:
        for i in range(7):
            for name, directory in (builds if i % 2 else reversed(builds)):
                row = sample(Path(tmp) / name, directory, name)
                if i:  # The first launch populates each temporary SD directory.
                    writer.writerow([i, *row])
                    sys.stdout.flush()
