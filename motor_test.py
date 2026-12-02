#!/usr/bin/env python3
"""
Bench test cho Nidec 24H055M020 tren Raspberry Pi 3B+ (khong can cFS).

  PWM toc do : GPIO18 (pwmchip0/pwm0), XUNG NGUOC: muc cao = cham/dung, muc thap = nhanh
  DIR        : GPIO23
  Encoder A/B: GPIO17 / GPIO27, 100 PPR, giai ma x4 = 400 canh/vong

Chay (dung service truoc, neu khong chan se bi ban):
  sudo systemctl stop adcs-cfs
  sudo python3 motor_test.py 20 40 60          # moi muc duty giu 5 s
  sudo python3 motor_test.py 30 --hold 10 --dir -1 --freq 1500
  sudo python3 motor_test.py 0 --hold 20       # khong cap ga: quay tay de thu encoder

"duty" o day la % TOC DO (0 = dung). Viec dao xung do polarity=inversed cua kernel lo.
Ctrl+C hoac loi bat ky deu dua chan toc do ve muc dung.
"""
import argparse
import math
import os
import sys
import time

PWM = "/sys/class/pwm/pwmchip0/pwm0"
PWMCHIP = "/sys/class/pwm/pwmchip0"
PIN_DIR, PIN_A, PIN_B = 23, 17, 27
COUNTS_PER_REV = 400          # 100 PPR x4

# (trang thai cu << 2 | trang thai moi) -> buoc dem, trang thai = A<<1 | B
QDELTA = (0, 1, -1, 0, -1, 0, 0, 1, 1, 0, 0, -1, 0, -1, 1, 0)


def wr(name, value):
    with open(f"{PWM}/{name}", "w") as f:
        f.write(str(value))


def rd(name):
    with open(f"{PWM}/{name}") as f:
        return f.read().strip()


def pwm_setup(freq_hz):
    """PWM luon BAT, polarity inversed, duty 0 = chan giu muc cao = dung."""
    if not os.path.isdir(PWM):
        with open(f"{PWMCHIP}/export", "w") as f:
            f.write("0")
        time.sleep(0.5)
    period = int(1e9 / freq_hz)
    if rd("polarity") == "inversed" and rd("enable") == "1" and int(rd("period")) == period:
        wr("duty_cycle", 0)               # da dung cau hinh: khong tat PWM (tat = chan thap = het ga)
        return period
    wr("enable", 0)
    try:
        wr("duty_cycle", 0)               # kernel cu tu choi khi period con bang 0
    except OSError:
        pass
    wr("period", period)
    wr("duty_cycle", 0)
    wr("polarity", "inversed")
    wr("enable", 1)
    return period


def pwm_speed(period, pct):
    pct = max(0.0, min(100.0, pct))
    wr("duty_cycle", int(period * pct / 100.0))


class Encoder:
    """Dem canh A/B bang lgpio. O toc do cao Python co the rot canh: so do se thap hon thuc te."""

    def __init__(self, lg, handle):
        self.lg, self.h = lg, handle
        self.pos = 0
        self.bad = 0
        for pin in (PIN_A, PIN_B):
            lg.gpio_claim_alert(handle, pin, lg.BOTH_EDGES, lg.SET_PULL_UP)
        self.ab = (lg.gpio_read(handle, PIN_A) << 1) | lg.gpio_read(handle, PIN_B)
        self.cbs = [lg.callback(handle, pin, lg.BOTH_EDGES, self._edge) for pin in (PIN_A, PIN_B)]

    def _edge(self, chip, gpio, level, tick):
        if level > 1:                      # watchdog/timeout event
            return
        a, b = (self.ab >> 1) & 1, self.ab & 1
        if gpio == PIN_A:
            a = level
        else:
            b = level
        new = (a << 1) | b
        step = QDELTA[(self.ab << 2) | new]
        if step == 0 and new != self.ab:
            self.bad += 1                  # nhay 2 buoc = da rot mot canh
        self.pos += step
        self.ab = new


def main():
    ap = argparse.ArgumentParser(description="Bench test Nidec 24H055M020 (PWM nguoc + encoder)")
    ap.add_argument("duty", nargs="+", type=float, help="cac muc %% toc do, lan luot (0..100)")
    ap.add_argument("--hold", type=float, default=5.0, help="giay giu moi muc (mac dinh 5)")
    ap.add_argument("--freq", type=float, default=2000.0, help="tan so PWM, Hz (mac dinh 2000)")
    ap.add_argument("--dir", type=int, choices=(1, -1), default=1, help="1 = DIR cao, -1 = DIR thap")
    ap.add_argument("--no-encoder", action="store_true", help="chi xuat PWM/DIR, khong doc encoder")
    args = ap.parse_args()

    if os.geteuid() != 0:
        sys.exit("Can chay bang sudo (ghi /sys/class/pwm).")
    if any(d < 0 or d > 100 for d in args.duty):
        sys.exit("duty phai trong khoang 0..100")

    try:
        import lgpio as lg
    except ImportError:
        sys.exit("Thieu lgpio: sudo apt install python3-lgpio")

    h = lg.gpiochip_open(0)
    enc = None
    period = None
    try:
        period = pwm_setup(args.freq)                       # dung truoc khi dung toi DIR
        lg.gpio_claim_output(h, PIN_DIR, 1 if args.dir > 0 else 0)
        if not args.no_encoder:
            enc = Encoder(lg, h)
        print(f"PWM {args.freq:.0f} Hz, polarity={rd('polarity')}, DIR={'cao' if args.dir > 0 else 'thap'}")
        print("  t(s)  duty%   canh/0.5s   rad/s      rpm")

        t0 = time.monotonic()
        for duty in args.duty:
            pwm_speed(period, duty)
            last_pos = enc.pos if enc else 0
            last_t = time.monotonic()
            samples = []
            end = last_t + args.hold
            while time.monotonic() < end:
                time.sleep(0.5)
                now = time.monotonic()
                if enc:
                    pos = enc.pos
                    w = 2 * math.pi * (pos - last_pos) / (COUNTS_PER_REV * (now - last_t))
                    print(f"{now - t0:6.1f}  {duty:5.1f}  {pos - last_pos:10d}  {w:8.2f}  {w * 60 / (2 * math.pi):8.1f}")
                    samples.append(w)
                    last_pos, last_t = pos, now
                else:
                    print(f"{now - t0:6.1f}  {duty:5.1f}")
            if enc and len(samples) >= 4 and duty > 0:
                tail = samples[len(samples) // 2:]          # nua sau: da on dinh hon
                avg = sum(tail) / len(tail)
                print(f"  -> duty {duty:.0f} %: trung binh {avg:.2f} rad/s, RAD_S_PER_DUTY ~ {abs(avg) / duty:.3f}")
        if enc and enc.bad:
            print(f"Canh bao: {enc.bad} lan rot canh encoder (toc do do duoc thap hon thuc te).")
    except KeyboardInterrupt:
        print("\nDung (Ctrl+C).")
    finally:
        if period is not None:
            try:
                wr("duty_cycle", 0)                         # muc dung; PWM van bat
            except OSError as e:
                print(f"KHONG dua duoc PWM ve muc dung: {e} - rut nguon motor!", file=sys.stderr)
        if enc:
            for cb in enc.cbs:
                cb.cancel()
        lg.gpiochip_close(h)
        print("Da dua toc do ve muc dung (duty 0, chan giu muc cao).")


if __name__ == "__main__":
    main()
