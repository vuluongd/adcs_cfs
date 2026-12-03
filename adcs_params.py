#!/usr/bin/env python3
import socket, struct, sys

MID, CC, PORT = 0x18E8, 5, 1234     # ADCS_APP_CMD_MID, SET_PARAMS, ci_lab cpu1

if len(sys.argv) != 4:
    sys.exit("dung: adcs_params.py KP OMEGA_LIMIT DEADBAND_RAD   (vd: 50 15 0.035)")
kp, lim, db = (float(x) for x in sys.argv[1:4])

payload = struct.pack("<fffI", kp, lim, db, 0)      # AllowSimulated = 0
total = 8 + len(payload)
pkt = bytearray(struct.pack(">HHH", MID, 0xC000, total - 7)) + bytes([CC, 0]) + payload
c = 0xFF
for b in pkt:
    c ^= b
pkt[7] = c
print("gui:", bytes(pkt).hex())
socket.socket(socket.AF_INET, socket.SOCK_DGRAM).sendto(bytes(pkt), ("127.0.0.1", PORT))
