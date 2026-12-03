#!/usr/bin/env python3
# Mode 2: dat goc quay TUONG DOI tinh tu vi tri hien tai cua than (tu chuyen sang mode 2).
# Duong = quay sang phai (cung quy uoc voi bearing cua light_app), |goc| <= 180 do.
import math, socket, struct, sys

MID, CC, PORT = 0x18E8, 6, 1234     # ADCS_APP_CMD_MID, SET_TARGET_ANGLE, ci_lab cpu1

if len(sys.argv) != 2:
    sys.exit("dung: adcs_angle.py GOC_DO   (vd: 90 = quay phai 90 do, -45 = quay trai 45 do)")
deg = float(sys.argv[1])
if not -180.0 <= deg <= 180.0:
    sys.exit("goc phai trong khoang -180..180 do")

payload = struct.pack("<f", math.radians(deg))
total = 8 + len(payload)
pkt = bytearray(struct.pack(">HHH", MID, 0xC000, total - 7)) + bytes([CC, 0]) + payload
c = 0xFF
for b in pkt:
    c ^= b
pkt[7] = c
print("gui:", bytes(pkt).hex())
socket.socket(socket.AF_INET, socket.SOCK_DGRAM).sendto(bytes(pkt), ("127.0.0.1", PORT))
