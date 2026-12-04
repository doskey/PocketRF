"""Run the same binaries in alternating order. Write one CSV row per backend/run."""
import argparse
import csv
from pathlib import Path
import statistics
import subprocess
import sys


def run(binary, *args):
    result = subprocess.run(
        [binary, *args], stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
        text=True, timeout=60,
    )
    if result.returncode:
        raise RuntimeError(f"{binary.name} returned {result.returncode}\n{result.stdout}")
    return result.stdout


def metrics(output, label):
    line, = (line for line in output.splitlines() if line.startswith(label + " "))
    return dict(field.split("=") for field in line.split()[1:])


def sample(build, index, backend):
    suffix = "_linux" if backend == "linux" else ""
    suite = metrics(run(build / ("furi_official" + suffix)), "furi_official")
    if (suite["tests"], suite["assertions"], suite["failures"]) != ("9", "712", "0"):
        raise RuntimeError(f"unexpected suite result: {suite}")
    run(build / ("furi_smoke" + suffix))
    probe = run(build / ("furi_contracts" + suffix), "--measure")
    idle = metrics(probe, "idle")
    echo = metrics(probe, "echo")
    if echo["samples"] != "2000" or "furi_contracts PASS" not in probe:
        raise RuntimeError(probe)
    return {
        "round": index,
        "backend": backend,
        **suite,
        **{"idle_" + key: value for key, value in idle.items()},
        **{"echo_" + key: value for key, value in echo.items()},
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("--rounds", type=int, default=20)
    args = parser.parse_args()
    if args.rounds < 1:
        parser.error("--rounds must be positive")
    rows = {"freertos": [], "linux": []}
    writer = None
    for i in range(1, args.rounds + 1):
        order = ("freertos", "linux") if i % 2 else ("linux", "freertos")
        for name in order:
            print(f"{i}/{args.rounds} {name}", file=sys.stderr)
            row = sample(args.build.resolve(), i, name)
            if writer is None:
                writer = csv.DictWriter(sys.stdout, fieldnames=list(row), lineterminator="\n")
                writer.writeheader()
            writer.writerow(row)
            sys.stdout.flush()
            rows[name].append(row)

    for name, data in rows.items():
        print(f"{name} medians", file=sys.stderr)
        for key in ("wall_ms", "cpu_ms", "idle_cpu_ms", "idle_switches",
                    "echo_p50_us", "echo_p99_us"):
            median = statistics.median(float(row[key]) for row in data)
            print(f"  {key} {median:.3f}", file=sys.stderr)


if __name__ == "__main__":
    main()
