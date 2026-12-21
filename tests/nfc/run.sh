#!/bin/sh
# Fake Chameleon (13.56 MHz) on a pty + the driver test; then check what the fake ended with.
set -e
BIN="$1"
DIR=$(cd "$(dirname "$0")" && pwd)
STATE=$(mktemp)
FIFO=$(mktemp -u)
mkfifo "$FIFO"
python3 "$DIR/fake_chameleon_hf.py" "$STATE" < "$FIFO" > "$STATE.tty" &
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
problems = []
if s["flash_writes"] != 0:
    problems.append(f"{s['flash_writes']} slot write(s) to flash: {s['flash']}")
if s["flash"].get("7") != "user-slot-8" or s["flash"].get("2") != "user-slot-3":
    problems.append(f"flash changed: {s['flash']}")
if s["slots"][7] != {"hf_type": 1001, "hf_enabled": True}:
    problems.append(f"slot 8 not given back: {s['slots'][7]}")
if s["active"] != 2:
    problems.append(f"active slot {s['active']}, was 2")
if s["mode"] != 0:
    problems.append(f"device mode {s['mode']}, was tag mode")
if s["mf_block_4"] != "00112233445566778899aabbccddeeff":
    problems.append(f"MIFARE block 4 {s['mf_block_4']}")
if not s["anticoll"] or not s["anticoll"].startswith("0704112233445566"):
    problems.append(f"anticollision data {s['anticoll']}")
for p in problems:
    print("fake_chameleon_hf:", p, file=sys.stderr)
sys.exit(1 if problems else 0)
PY
rm -f "$STATE"
exit $RC
