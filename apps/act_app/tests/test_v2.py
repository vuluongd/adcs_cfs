import argparse
import time
import lgpio


def parse_args():
    parser = argparse.ArgumentParser(
        description="Chay dong co o toc do (duty) co dinh tren Raspberry Pi 3 cho toi khi bam Ctrl+C."
    )
    parser.add_argument("--pwm-pin", type=int, default=12, help="Chan GPIO PWM (mac dinh: 12)")
    parser.add_argument("--dir-pin", type=int, default=24, help="Chan GPIO DIR (mac dinh: 24)")
    parser.add_argument("--brake-pin", type=int, default=23, help="Chan GPIO phanh (mac dinh: 23)")

    parser.add_argument(
        "--brake-active-low",
        action="store_true",
        default=True,
        help="Muc thap (0) la phanh (mac dinh: True)",
    )
    parser.add_argument(
        "--brake-active-high",
        dest="brake_active_low",
        action="store_false",
        help="Muc cao (1) la phanh",
    )
    parser.add_argument(
        "--pwm-invert",
        action="store_true",
        default=False,
        help="Dao nguoc duty (100 - duty) neu PWM chay nguoc",
    )

    parser.add_argument("--freq", type=int, default=10000, help="Tan so PWM Hz (mac dinh: 1000)")
    parser.add_argument("--duty", type=float, default=90.0, help="Duty co dinh %% (mac dinh: 90.0)")
    parser.add_argument("--duty-min", type=float, default=10.0, help="Duty toi thieu %% (mac dinh: 10.0)")
    parser.add_argument("--duty-max", type=float, default=95.0, help="Duty toi da %% (mac dinh: 95.0)")
    parser.add_argument("--dir", type=int, choices=[0, 1], default=1, help="Chieu quay 0 hoac 1 (mac dinh: 1)")

    parser.add_argument("--ramp-step", type=float, default=5.0, help="Buoc tang duty khi khoi dong %% (mac dinh: 5.0)")
    parser.add_argument("--ramp-dt", type=float, default=0.02, help="Khoang tre moi buoc ramp (giay, mac dinh: 0.02)")
    parser.add_argument("--status-interval", type=float, default=2.0, help="Chu ky in trang thai giay (mac dinh: 2.0)")
    return parser.parse_args()


class FixedSpeedRunner:
    def __init__(self, cfg: argparse.Namespace):
        self.cfg = cfg
        self.current_duty = 0.0
        self.dir_val = 1 if cfg.dir else 0

        self.handle = lgpio.gpiochip_open(0)
        if self.handle < 0:
            raise RuntimeError(f"Khong mo duoc gpiochip0 (ma loi: {self.handle})")

        brake_idle = 0 if self.cfg.brake_active_low else 1
        lgpio.gpio_claim_output(self.handle, self.cfg.dir_pin, self.dir_val)
        lgpio.gpio_claim_output(self.handle, self.cfg.brake_pin, brake_idle)
        lgpio.gpio_claim_output(self.handle, self.cfg.pwm_pin, 0)
        lgpio.tx_pwm(self.handle, self.cfg.pwm_pin, self.cfg.freq, 0.0)

    def _clamp_duty(self, duty: float) -> float:
        if duty <= 0.0:
            return 0.0
        return max(self.cfg.duty_min, min(self.cfg.duty_max, float(duty)))

    def _write_pwm(self, logical_duty: float, active: bool):
        if not active or logical_duty <= 0.0:
            lgpio.tx_pwm(self.handle, self.cfg.pwm_pin, self.cfg.freq, 0.0)
            return
        clamped = self._clamp_duty(logical_duty)
        out_duty = (100.0 - clamped) if self.cfg.pwm_invert else clamped
        out_duty = max(0.0, min(100.0, out_duty))
        lgpio.tx_pwm(self.handle, self.cfg.pwm_pin, self.cfg.freq, out_duty)

    def brake(self):
        self._write_pwm(0.0, active=False)
        brake_level = 0 if self.cfg.brake_active_low else 1
        lgpio.gpio_write(self.handle, self.cfg.brake_pin, brake_level)
        self.current_duty = 0.0

    def release_brake(self):
        release_level = 1 if self.cfg.brake_active_low else 0
        lgpio.gpio_write(self.handle, self.cfg.brake_pin, release_level)

    def ramp_to_target(self):
        target = self._clamp_duty(self.cfg.duty)
        step = max(0.1, float(self.cfg.ramp_step))
        dt = max(0.001, float(self.cfg.ramp_dt))

        if target <= 0.0:
            self.brake()
            return

        self.release_brake()
        while abs(self.current_duty - target) > 1e-6:
            if self.current_duty < target:
                self.current_duty = min(target, self.current_duty + step)
            else:
                self.current_duty = max(target, self.current_duty - step)
            self._write_pwm(self.current_duty, active=True)
            time.sleep(dt)
    def run_forever(self):
        self.ramp_to_target()
        eff_duty = self._clamp_duty(self.cfg.duty)
        print(
            f"Dang chay co dinh: PWM=GPIO{self.cfg.pwm_pin} ({self.cfg.freq}Hz, invert={self.cfg.pwm_invert}), "
            f"DIR=GPIO{self.cfg.dir_pin} ({self.dir_val}), BRAKE=GPIO{self.cfg.brake_pin} (nha phanh), "
            f"duty={eff_duty}%. Nhan Ctrl+C de phanh va dung."
        )
        t0 = time.monotonic()
        interval = max(0.2, float(self.cfg.status_interval))
        while True:
            time.sleep(interval)
            elapsed = time.monotonic() - t0
            print(f"[RUNNING] elapsed={elapsed:.1f}s | dir={self.dir_val} | duty={eff_duty:.1f}%")

    def close(self):
        try:
            self.brake()
        finally:
            lgpio.gpiochip_close(self.handle)


def main():
    cfg = parse_args()
    runner = FixedSpeedRunner(cfg)
    try:
        runner.run_forever()
    except KeyboardInterrupt:
        print("\nNhan Ctrl+C: dang kich hoat phanh va tat PWM...")
    finally:
        runner.close()
        print("Da dung va phanh an toan.")


if __name__ == "__main__":
    main()