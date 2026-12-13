#!/bin/sh
# Fake Chameleon on a pty + the driver test; then check what the fake ended with.
set -e
BIN="$1"
DIR=$(cd "$(dirname "$0")" && pwd)
STATE=$(mktemp)
FIFO=$(mktemp -u)
mkfifo "$FIFO"
python3 "$DIR/fake_chameleon.py" "$STATE" < "$FIFO" > "$STATE.tty" &
PID=$!
exec 3> "$FIFO"
for i in $(seq 50); do [ -s "$STATE.tty" ] && break; sleep 0.1; done
TTY=$(head -n1 "$STATE.tty")
RC=0
"$BIN" "$TTY" || RC=$?
exec 3>&-
wait $PID
rm -f "$FIFO" "$STATE.tty"
python3 - "$STATE" <<'PY' || RC=1
import json, sys
s = json.load(open(sys.argv[1]))
slot8 = s["slots"][7]
problems = []
if slot8 != {"lf_type": 170, "lf_enabled": True, "id": "01020304"}:
    problems.append(f"slot 8 not given back: {slot8}")
if s["active"] != 2:
    problems.append(f"active slot {s['active']}, was 2")
if s["mode"] != 0:
    problems.append(f"device mode {s['mode']}, was tag mode")
if s["t55xx"] != {"0": "00148040", "1": "ff8c6526"}:
    problems.append(f"T5577 blocks {s['t55xx']}")
for p in problems:
    print("fake_chameleon:", p, file=sys.stderr)
sys.exit(1 if problems else 0)
PY
rm -f "$STATE"
exit $RC
