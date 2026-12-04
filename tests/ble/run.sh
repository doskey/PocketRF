#!/bin/bash
# End-to-end BLE test without a radio: a private D-Bus bus, tests/bluez_mock
# playing bluetoothd and a phone, and FilpperApp in headless mode.
#   1. phone app link: RPC ping over the serial service
#   2. Remote Bluetooth app: HID profile swap and key reports
# usage: tests/ble/run.sh <build dir>
set -eu
BUILD=$(cd "${1:-build}" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
OUT=$(mktemp -d)
trap 'kill $DBUS_PID 2>/dev/null; rm -rf "$OUT"' EXIT

cat > "$OUT/bus.conf" <<CONF
<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <type>session</type>
  <listen>unix:dir=$OUT</listen>
  <auth>EXTERNAL</auth>
  <policy context="default">
    <allow send_destination="*" eavesdrop="true"/>
    <allow eavesdrop="true"/>
    <allow own="*"/>
  </policy>
</busconfig>
CONF
dbus-daemon --config-file="$OUT/bus.conf" --print-address=3 --print-pid=4 --fork \
    3>"$OUT/addr" 4>"$OUT/pid"
DBUS_PID=$(cat "$OUT/pid")
export DBUS_SYSTEM_BUS_ADDRESS=$(head -1 "$OUT/addr")

# Bluetooth on (bt settings SavedStruct: magic 0x19, version 0, enabled=1)
export FILPPER_HOME=$OUT/home
export FILPPER_SD="$FILPPER_HOME/sd" FILPPER_RESOURCES="$BUILD/resources"
export FILPPER_CAP_POWER=0 FILPPER_NFC_OVERLAY=0 FILPPER_NO_RT=1
export FILPPER_SPI_NFC=/dev/null FILPPER_SPI_SUBGHZ=/dev/null FILPPER_GPIOCHIP=/dev/null
export FILPPER_AUDIO_DEVICE=null FILPPER_BT=1
mkdir -p "$FILPPER_HOME/sd/.int"
printf '\x19\x00\x01\x00\x00\x00\x00\x00\x01' > "$FILPPER_HOME/sd/.int/.bt.settings"
sed "s|\$OUT|$OUT|g" "$HERE/script.txt" > "$OUT/script.txt"

MOCK_EXPECT_HID=1 "$BUILD/bluez_mock" 16 > "$OUT/mock.log" 2>&1 &
MOCK=$!
sleep 0.5
FILPPER_DISPLAY=headless FILPPER_SCRIPT=$OUT/script.txt timeout 30 "$BUILD/filpper" \
    > "$OUT/filpper.log" 2>&1 || { echo "filpper failed"; tail -20 "$OUT/filpper.log"; exit 1; }
if wait $MOCK; then
    grep -E 'PASS|FAIL' "$OUT/mock.log"
else
    grep -v '^    ' "$OUT/mock.log"
    exit 1
fi
