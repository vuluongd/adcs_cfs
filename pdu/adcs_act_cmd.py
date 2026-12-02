#!/usr/bin/env python3
import argparse
import socket
import struct
import sys

sys.path.insert(0, "/home/pi3/adcs_cfs/pdu")
from cfs_cmd import build_cmd

MID_ADCS_CMD = 0x18E8
MID_ACT_CMD  = 0x18E0

CC_ADCS_SET_MODE       = 4
CC_ACT_SET_WHEEL_SPEED = 4
CC_ACT_STOP_WHEEL      = 5


def send_pkt(host: str, port: int, pkt: bytes, label: str) -> None:
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.sendto(pkt, (host, port))
    print(f"Sent {label} ({len(pkt)} bytes) -> {host}:{port} [{pkt.hex()}]")


def main() -> None:
    ap = argparse.ArgumentParser(description="Điều khiển ADCS_APP và ACT_APP qua CI_LAB UDP")
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=1234)
    ap.add_argument("--endian", choices=["little", "big"], default="little")
    sub = ap.add_subparsers(dest="action", required=True)

    p_mode = sub.add_parser("mode", help="Đặt chế độ ADCS_APP (0=DISABLED, 1=TRACKING)")
    p_mode.add_argument("value", type=int, choices=[0, 1])
    p_mode.add_argument("--u8", action="store_true", help="Gửi payload 1 byte uint8 thay vì 4 byte uint32")

    p_spd = sub.add_parser("speed", help="Đặt tốc độ bánh đà trực tiếp cho ACT_APP (rad/s)")
    p_spd.add_argument("omega", type=float)

    sub.add_parser("stop", help="Dừng bánh đà (ACT_APP STOP_WHEEL)")

    args = ap.parse_args()
    e = "<" if args.endian == "little" else ">"

    if args.action == "mode":
        payload = struct.pack(e + ("B" if args.u8 else "I"), args.value)
        send_pkt(args.host, args.port, build_cmd(MID_ADCS_CMD, CC_ADCS_SET_MODE, payload),
                 f"ADCS SET_MODE={args.value}")
    elif args.action == "speed":
        payload = struct.pack(e + "f", args.omega)
        send_pkt(args.host, args.port, build_cmd(MID_ACT_CMD, CC_ACT_SET_WHEEL_SPEED, payload),
                 f"ACT SET_WHEEL_SPEED={args.omega}")
    elif args.action == "stop":
        send_pkt(args.host, args.port, build_cmd(MID_ACT_CMD, CC_ACT_STOP_WHEEL, b""),
                 "ACT STOP_WHEEL")


if __name__ == "__main__":
    main()