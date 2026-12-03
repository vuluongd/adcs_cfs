#!/usr/bin/env python3
import socket, struct, sys

MID, CC, PORT = 0x18E8, 4, 1234          # ADCS_APP_CMD_MID, SET_MODE, ci_lab cpu1

def build(mode):
    payload = struct.pack("<I", mode)    # giả định Mode là uint32, little-endian
    total = 8 + len(payload)             # 6 byte primary + 2 byte secondary + payload
    pkt = bytearray(struct.pack(">HHH", MID, 0xC000, total - 7))
    pkt += bytes([CC, 0]) + payload      # function code, checksum tạm = 0
    c = 0xFF
    for b in pkt:
        c ^= b
    pkt[7] = c                           # checksum cFS: 0xFF xor mọi byte
    return bytes(pkt)

if len(sys.argv) != 2 or sys.argv[1] not in ("0", "1", "2"):
    sys.exit("dung: adcs_mode.py 0|1|2   (0 = DISABLED, 1 = TRACKING, 2 = ANGLE: giu tai cho, roi dung adcs_angle.py)")
pkt = build(int(sys.argv[1]))
print("gui:", pkt.hex())
socket.socket(socket.AF_INET, socket.SOCK_DGRAM).sendto(pkt, ("127.0.0.1", PORT))