#!/usr/bin/env python3
"""A Chameleon Ultra with 13.56 MHz cards in its field, on a pseudo terminal,
for tests/nfc/nfc_chameleon_test.c.

Reader side: HF14A_RAW with an NTAG213 in the field (REQA, anticollision of a
7-byte UID, SELECT, READ, GET_VERSION, HLTA), and MIFARE Classic 1K commands
(auth/read/write with key FFFFFFFFFFFF).

Tag side: slots as the firmware keeps them. Each slot's data lives in
"flash"; the active slot's data is a RAM copy. Setting a slot's tag type
reloads it from flash; changing the active slot writes the old slot's RAM copy
back to flash if it changed. The test checks that PocketRF never caused such
a write and gave slot 8 back.

Prints the pty path, serves until stdin closes, then writes its state as JSON
to argv[1].
"""
import json, os, pty, select, struct, sys, tty

state_path = sys.argv[1]
master, slave = pty.openpty()
tty.setraw(slave)
print(os.ttyname(slave), flush=True)

SUCCESS, PAR_ERR, MODE_ERR = 0x68, 0x60, 0x66
HF_OK, HF_NO, MF_AUTH = 0x00, 0x01, 0x06

UID = bytes.fromhex("04112233445566")
PAGES = [UID[0:3] + bytes([0x88 ^ UID[0] ^ UID[1] ^ UID[2]]),
         UID[3:7], bytes([UID[3] ^ UID[4] ^ UID[5] ^ UID[6], 0x48, 0, 0]),
         bytes.fromhex("E1101200")] + [bytes([i, i, i, i]) for i in range(4, 45)]
VERSION = bytes.fromhex("0004040201000F03")
MF_KEY = bytes.fromhex("FFFFFFFFFFFF")
# sector 5 uses another well-known key (in the Flipper's system dictionary)
MF_KEYS = {s: MF_KEY for s in range(16)}
MF_KEYS[5] = bytes.fromhex("A0A1A2A3A4A5")
mf_blocks = [bytes((b * 16 + i) & 0xFF for i in range(16)) for b in range(64)]
for sector in range(16):
    mf_blocks[sector * 4 + 3] = MF_KEYS[sector] + bytes.fromhex("FF078069") + MF_KEYS[sector]
MF_UID = bytes.fromhex("A1B2C3D4")
mf_blocks[0] = MF_UID + bytes([MF_UID[0] ^ MF_UID[1] ^ MF_UID[2] ^ MF_UID[3], 0x08, 0x04, 0x00]) + bytes(8)
# FAKE_CARD=mfc: a MIFARE Classic 1K in the field instead of the NTAG213
CARD = os.environ.get("FAKE_CARD", "ntag")

state = {
    "mode": 0,
    "active": 2,
    "flash_writes": 0,
    # slot 8 (index 7) holds the user's own MIFARE 1K; slot 3 is active
    "slots": [{"hf_type": 0, "hf_enabled": False} for _ in range(8)],
    "anticoll": None,
    "detection": False,
}
state["slots"][7] = {"hf_type": 1001, "hf_enabled": True}
state["slots"][2] = {"hf_type": 1100, "hf_enabled": True}
flash = {7: "user-slot-8", 2: "user-slot-3"}
ram = {"slot": 2, "data": flash[2], "loaded": flash[2]}


def crc_a(data):
    crc = 0x6363
    for b in data:
        b ^= crc & 0xFF
        b = (b ^ (b << 4)) & 0xFF
        crc = (crc >> 8) ^ (b << 8) ^ (b << 3) ^ (b >> 4)
    return bytes([crc & 0xFF, crc >> 8])


def with_crc(data):
    return data + crc_a(data)


def lrc(b):
    return (0x100 - sum(b)) & 0xFF


def frame(cmd, status, data=b""):
    head = bytearray(struct.pack("!BBHHH", 0x11, 0, cmd, status, len(data)))
    head[1] = lrc(head[:1])
    head.append(lrc(head))
    body = bytes(head) + data
    return body + bytes([lrc(body)])


def card(bits, data):
    return mfc_card(bits, data) if CARD == "mfc" else ntag_card(bits, data)


def mfc_card(bits, data):
    """MIFARE Classic 1K (4-byte UID): anticollision and the plain AUTH nonce."""
    if bits == 7 and data[0] in (0x26, 0x52):
        return bytes([0x04, 0x00])
    if bits % 8:
        return None
    if len(data) == 2 and data[0] == 0x93 and data[1] == 0x20:
        return MF_UID + bytes([MF_UID[0] ^ MF_UID[1] ^ MF_UID[2] ^ MF_UID[3]])
    if len(data) < 3 or crc_a(data[:-2]) != data[-2:]:
        return None
    body = data[:-2]
    if body[0] == 0x93 and body[1] == 0x70:
        return with_crc(bytes([0x08]))
    if body[0] in (0x60, 0x61) and body[1] < 64:
        return bytes([0x01, 0x20, 0x01, 0x45])  # tag nonce
    return None


def ntag_card(bits, data):
    """NTAG213 answer to one frame, or None."""
    if bits == 7 and data[0] in (0x26, 0x52):
        return bytes([0x44, 0x00])
    if bits % 8:
        return None
    if len(data) >= 2 and data[1] != 0x70 and data[0] in (0x93, 0x95) and data[1] == 0x20:
        if data[0] == 0x93:
            ct = bytes([0x88]) + UID[0:3]
        else:
            ct = UID[3:7]
        return ct + bytes([ct[0] ^ ct[1] ^ ct[2] ^ ct[3]])
    if len(data) < 3 or crc_a(data[:-2]) != data[-2:]:
        return None
    body = data[:-2]
    if body[0] == 0x93 and body[1] == 0x70:
        return with_crc(bytes([0x04]))
    if body[0] == 0x95 and body[1] == 0x70:
        return with_crc(bytes([0x00]))
    if body[0] == 0x30:
        p = body[1]
        out = b"".join(PAGES[(p + i) % len(PAGES)] for i in range(4))
        return with_crc(out)
    if body[0] == 0x60:
        return with_crc(VERSION)
    if body[0] == 0x3C:  # READ_SIG
        return with_crc(bytes(range(32)))
    if body[0] == 0x39:  # READ_CNT
        return with_crc(bytes([5, 0, 0]))
    if body[0] == 0x3A:  # FAST_READ
        first, last = body[1], body[2]
        return with_crc(b"".join(PAGES[p % len(PAGES)] for p in range(first, last + 1)))
    if body[0] == 0x1B:  # PWD_AUTH: no password set -> NAK
        return bytes([0x00])
    return None  # HLTA and the rest: no answer


def mf1(data):
    key_type, block, key = data[0], data[1], data[2:8]
    if key_type not in (0x60, 0x61) or block >= 64 or key != MF_KEYS[block // 4]:
        return MF_AUTH
    return HF_OK


def set_active(new):
    old = state["active"]
    if ram["data"] != ram["loaded"]:
        flash[old] = ram["data"]
        state["flash_writes"] += 1
    state["active"] = new
    ram.update(slot=new, data=flash.get(new), loaded=flash.get(new))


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
        set_active(data[0])
        return SUCCESS, b""
    if cmd == 1019:
        return SUCCESS, b"".join(struct.pack("!HH", x["hf_type"], 0) for x in s)
    if cmd == 1023:
        return SUCCESS, b"".join(bytes([1 if x["hf_enabled"] else 0, 0]) for x in s)
    if cmd == 1004:
        slot, t = data[0], struct.unpack("!H", data[1:3])[0]
        s[slot]["hf_type"] = t
        if slot == state["active"]:
            ram.update(data=flash.get(slot), loaded=flash.get(slot))
        return SUCCESS, b""
    if cmd == 1006:
        if data[1] == 2:
            s[data[0]]["hf_enabled"] = bool(data[2])
        return SUCCESS, b""
    if cmd == 1024:
        if data[1] == 2:
            s[data[0]].update(hf_type=0, hf_enabled=False)
            flash.pop(data[0], None)
        return SUCCESS, b""
    if cmd == 4004:  # MF1_SET_DETECTION_ENABLE
        state["detection"] = bool(data[0])
        return SUCCESS, b""
    if cmd == 4005:  # MF1_GET_DETECTION_COUNT
        return SUCCESS, struct.pack("!I", 2 if state["detection"] else 0)
    if cmd == 4006:  # MF1_GET_DETECTION_LOG
        start = struct.unpack("!I", data[0:4])[0]
        logs = [
            bytes([4, 0]) + bytes.fromhex("a1b2c3d4") + bytes.fromhex("11223344")
            + bytes.fromhex("55667788") + bytes.fromhex("99aabbcc"),
            bytes([4, 1]) + bytes.fromhex("a1b2c3d4") + bytes.fromhex("22334455")
            + bytes.fromhex("66778899") + bytes.fromhex("aabbccdd"),
        ]
        return SUCCESS, b"".join(logs[start:])
    if cmd in (4000, 4022, 4001, 4011, 4013, 4017, 4024, 4026):
        ram["data"] = f"pocketrf-{cmd}-{data.hex()[:16]}"
        if cmd == 4001:
            state["anticoll"] = data.hex()
        return SUCCESS, b""
    if cmd == 2010:
        if state["mode"] != 1:
            return MODE_ERR, b""
        bits = struct.unpack("!H", data[3:5])[0]
        tx = data[5:]
        if bits == 0:
            return HF_OK, b""
        answer = card(bits, tx) if data[0] & 0x40 else None
        if answer is None:
            return HF_NO, b""
        return HF_OK, answer
    if cmd in (2007, 2008, 2009):
        if state["mode"] != 1:
            return MODE_ERR, b""
        status = mf1(data)
        if status != HF_OK:
            return status, b""
        if cmd == 2008:
            return HF_OK, mf_blocks[data[1]]
        if cmd == 2009:
            mf_blocks[data[1]] = data[8:24]
        return HF_OK, b""
    return 0x67, b""


buf = b""
while True:
    r, _, _ = select.select([master, sys.stdin], [], [])
    if sys.stdin in r:
        if not sys.stdin.readline():
            break
    if master in r:
        try:
            buf += os.read(master, 8192)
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

state["flash"] = flash
state["mf_block_4"] = mf_blocks[4].hex()
state["detection_final"] = state["detection"]
with open(state_path, "w") as f:
    json.dump(state, f)
