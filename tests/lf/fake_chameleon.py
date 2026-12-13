#!/usr/bin/env python3
"""A Chameleon Ultra on a pseudo terminal, for tests/lf_chameleon_test.c.

Speaks the Chameleon USB frame protocol (firmware 2.2+) for the commands
PocketRF uses. Prints the pty path, then serves until stdin closes. At exit
it writes its state (slots, mode, written T5577 blocks) as JSON to argv[1].
"""
import json, os, pty, select, struct, sys, tty

state_path = sys.argv[1]
master, slave = pty.openpty()
tty.setraw(slave)
print(os.ttyname(slave), flush=True)

SUCCESS, LF_OK, LF_NONE, PAR_ERR, MODE_ERR = 0x68, 0x40, 0x41, 0x60, 0x66
state = {
    "mode": 0,  # tag mode, as a Chameleon is normally carried
    "active": 2,
    "slots": [{"lf_type": 0, "lf_enabled": False, "id": ""} for _ in range(8)],
    "t55xx": {},
    "scans": 0,
}
# slot 8 holds the user's own Viking card
state["slots"][7] = {"lf_type": 170, "lf_enabled": True, "id": "01020304"}
EM_TAG = bytes([0x00, 103, 0x1A, 0x2B, 0x3C, 0x4D, 0x5E])
SET_EMU = {5000: 100, 5002: 200, 5004: 170, 5006: 150, 5008: 201, 5010: 180}


def lrc(b):
    return (0x100 - sum(b)) & 0xFF


def frame(cmd, status, data=b""):
    head = bytearray(struct.pack("!BBHHH", 0x11, 0, cmd, status, len(data)))
    head[1] = lrc(head[:1])
    head.append(lrc(head))
    body = bytes(head) + data
    return body + bytes([lrc(body)])


def handle(cmd, data):
    s = state["slots"]
    if cmd == 1000:
        return SUCCESS, bytes([2, 3])
    if cmd == 1033:
        return SUCCESS, bytes([0])
    if cmd == 1002:
        return SUCCESS, bytes([state["mode"]])
    if cmd == 1001:
        state["mode"] = data[0]
        return SUCCESS, b""
    if cmd == 1018:
        return SUCCESS, bytes([state["active"]])
    if cmd == 1003:
        state["active"] = data[0]
        return SUCCESS, b""
    if cmd == 1019:
        return SUCCESS, b"".join(struct.pack("!HH", 0, x["lf_type"]) for x in s)
    if cmd == 1023:
        return SUCCESS, b"".join(bytes([0, 1 if x["lf_enabled"] else 0]) for x in s)
    if cmd == 1004:
        slot, t = data[0], struct.unpack("!H", data[1:3])[0]
        s[slot]["lf_type"] = t
        s[slot]["id"] = ""
        return SUCCESS, b""
    if cmd == 1006:
        s[data[0]]["lf_enabled"] = bool(data[2])
        return SUCCESS, b""
    if cmd == 1024:
        s[data[0]] = {"lf_type": 0, "lf_enabled": False, "id": ""}
        return SUCCESS, b""
    if cmd in SET_EMU:
        slot = s[state["active"]]
        if slot["lf_type"] != SET_EMU[cmd]:
            return PAR_ERR, b""
        slot["id"] = data.hex()
        return SUCCESS, b""
    if cmd - 1 in SET_EMU:
        slot = s[state["active"]]
        if slot["lf_type"] != SET_EMU[cmd - 1]:
            return PAR_ERR, b""
        idb = bytes.fromhex(slot["id"])
        return SUCCESS, (struct.pack("!H", 100) + idb) if cmd == 5001 else idb
    if cmd == 3013:
        return SUCCESS, bytes([data[0], data[1], data[2], data[3]]) + bytes(12)
    if 3000 <= cmd < 3100:
        if state["mode"] != 1:
            return MODE_ERR, b""
        if cmd == 3016:
            block = data[0]
            state["t55xx"][str(block)] = data[1:5].hex()
            return LF_OK, b""
        state["scans"] += 1
        if cmd == 3000 and state["scans"] >= 3:
            return LF_OK, EM_TAG
        return LF_NONE, b""
    return 0x67, b""  # invalid command


buf = b""
while True:
    r, _, _ = select.select([master, sys.stdin], [], [])
    if sys.stdin in r:
        if not sys.stdin.readline():
            break
    if master in r:
        try:
            buf += os.read(master, 4096)
        except OSError:
            break
        while len(buf) >= 10:
            if buf[0] != 0x11:
                buf = buf[1:]
                continue
            _, _, cmd, _, n = struct.unpack("!BBHHH", buf[:8])
            if len(buf) < 10 + n:
                break
            data = buf[9:9 + n]
            buf = buf[10 + n:]
            status, reply = handle(cmd, data)
            os.write(master, frame(cmd, status, reply))

with open(state_path, "w") as f:
    json.dump(state, f)
