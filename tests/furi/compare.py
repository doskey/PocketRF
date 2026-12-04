"""Compare Furi backends or two builds of Linux Furi, alternating the order."""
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
    lines = [line for line in output.splitlines() if line.startswith(label + " ")]
    if len(lines) != 1:
        raise RuntimeError(f"Expected one {label} record. Rebuild both versions with the "
                           f"current tests/furi/contracts.c.\n{output}")
    return dict(field.split("=") for field in lines[0].split()[1:])


def sample(build, index, backend, workload):
    suffix = "" if backend == "freertos" else "_linux"
    suite = metrics(run(build / ("furi_official" + suffix)), "furi_official")
    if (suite["tests"], suite["assertions"], suite["failures"]) != ("9", "712", "0"):
        raise RuntimeError(f"unexpected suite result: {suite}")
    run(build / ("furi_smoke" + suffix))
    option, samples = {
        "burst": ("--measure", 2000),
        "sustained": ("--sustained", 200000),
        "sparse": ("--sparse", 500),
    }[workload]
    probe = run(build / ("furi_contracts" + suffix), option)
    idle = metrics(probe, "idle")
    echo = metrics(probe, "echo")
    batch = metrics(probe, "batch")
    if (int(echo["samples"]) != samples or int(batch["rounds"]) != samples + 100
            or "furi_contracts PASS" not in probe):
        raise RuntimeError(probe)
    return {
        "round": index,
        "backend": backend,
        "workload": workload,
        **suite,
        **{"idle_" + key: value for key, value in idle.items()},
        **{"echo_" + key: value for key, value in echo.items()},
        **{"batch_" + key: value for key, value in batch.items()},
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("--rounds", type=int, default=20)
    parser.add_argument("--baseline-build", type=Path,
                        help="Linux baseline built with the same test sources")
    parser.add_argument("--workload", choices=["burst", "sustained", "sparse"], default="burst")
    args = parser.parse_args()
    if args.rounds < 1:
        parser.error("--rounds must be positive")
    builds = {"baseline": args.baseline_build} if args.baseline_build else {"freertos": args.build}
    builds["linux"] = args.build
    rows = {name: [] for name in builds}
    writer = None
    for i in range(1, args.rounds + 1):
        order = list(builds) if i % 2 else list(reversed(builds))
        for name in order:
            print(f"{i}/{args.rounds} {name}", file=sys.stderr)
            row = sample(builds[name].resolve(), i, name, args.workload)
            if writer is None:
                writer = csv.DictWriter(sys.stdout, fieldnames=list(row), lineterminator="\n")
                writer.writeheader()
            writer.writerow(row)
            sys.stdout.flush()
            rows[name].append(row)

    for name, data in rows.items():
        print(f"{name} medians", file=sys.stderr)
        for key in ("wall_ms", "cpu_ms", "idle_cpu_ms", "idle_switches",
                    "echo_p50_us", "echo_p99_us", "batch_wall_ms", "batch_cpu_ms",
                    "batch_switches"):
            median = statistics.median(float(row[key]) for row in data)
            print(f"  {key} {median:.4f}", file=sys.stderr)

    reference, current = rows.values()
    for key in ("echo_p50_us", "echo_p99_us", "batch_wall_ms", "batch_cpu_ms"):
        a = [float(row[key]) for row in reference]
        b = [float(row[key]) for row in current]
        if min(b) <= 0:
            print(f"{key} below measurement resolution", file=sys.stderr)
            continue
        ratios = [x / y for x, y in zip(a, b)]
        print(f"{key} ratio of medians {statistics.median(a) / statistics.median(b):.2f}x, "
              f"median of paired ratios {statistics.median(ratios):.2f}x, "
              f"at least 100x in {sum(r >= 100 for r in ratios)}/{args.rounds} pairs",
              file=sys.stderr)


if __name__ == "__main__":
    main()
