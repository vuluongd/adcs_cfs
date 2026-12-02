#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE 1
#include <errno.h>
#include "act_motor.h"
#include <fcntl.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <linux/gpio.h>

void ACT_MotorDefaultConfig(ACT_MotorConfig_t *cfg)
{
    *cfg = (ACT_MotorConfig_t){
        .omega_max_rad_s = 300.0f,
        .slew_rad_s2     = 60.0f,   /* 0 -> 300 rad/s in 5 s                           */
        .pwm_freq_hz     = 20000.0f,
        .duty_min_pct    = 10.0f,
        .duty_max_pct    = 95.0f,   /* keep margin below 100 %                          */
        .rad_s_per_duty  = 3.0f,    /* TODO bench: 100 % -> 300 rad/s is a GUESS (service overrides it) */
        .sim_tau_s       = 0.8f,
        .stop_threshold  = 2.0f,    /* rad/s                                            */
        /* PI gain (output unit = % duty) */
        .use_pi          = 0,       /* 0 = open-loop (default), 1 = PI                  */
        .kp              = 0.15f,   /* % per rad/s, ~0.45 x feedforward slope (1/3)     */
        .ki              = 0.08f,
        .integral_max    = 20.0f,   /* % duty                                           */
        .use_encoder        = 1,       /* real encoder; falls back to open-loop if it is silent */
        .enc_counts_per_rev = 400.0f,  /* 100 PPR optical encoder, x4 quadrature decoding  */
        .enc_lpf_alpha      = 0.3f
    };
}

static int ACT_ConfigValid(const ACT_MotorConfig_t *c)
{
    return isfinite(c->omega_max_rad_s) && c->omega_max_rad_s > 0.0f &&
           isfinite(c->slew_rad_s2) && c->slew_rad_s2 > 0.0f &&
           isfinite(c->pwm_freq_hz) && c->pwm_freq_hz > 0.0f &&
           isfinite(c->duty_min_pct) && c->duty_min_pct > 0.0f &&
           isfinite(c->duty_max_pct) && c->duty_max_pct > c->duty_min_pct && c->duty_max_pct <= 100.0f &&
           isfinite(c->rad_s_per_duty) && c->rad_s_per_duty > 0.0f &&
           isfinite(c->sim_tau_s) && c->sim_tau_s > 0.0f &&
           isfinite(c->stop_threshold) && c->stop_threshold >= 0.0f &&
           isfinite(c->kp) && c->kp >= 0.0f &&
           isfinite(c->ki) && c->ki >= 0.0f &&
           isfinite(c->integral_max) && c->integral_max > 0.0f &&
           isfinite(c->enc_counts_per_rev) && c->enc_counts_per_rev > 0.0f &&
           isfinite(c->enc_lpf_alpha) && c->enc_lpf_alpha > 0.0f && c->enc_lpf_alpha <= 1.0f;
}

/* ------------------------------------------------------------------------- */
/* gpio backend: Raspberry Pi.  UNTESTED ON HARDWARE.                          */
/*                                                                             */
/* Speed   : hardware PWM (GPIO18 -> pwmchip0/pwm0), FIXED period, variable    */
/*           duty. The driver input is INVERTED (line HIGH = stop), so the     */
/*           PWM is NEVER disabled: duty 0 means "line held at the stop level".*/
/*           Disabling the PWM drops the pin LOW = full speed.                 */
/* DIR     : sysfs GPIO.  ENABLE / BRAKE: optional, "none" = not wired.        */
/*           NOTE: ACT_APP_GPIO_ENABLE/DIR/BRAKE are SYSFS numbers (on kernel  */
/*           >= 6.6 that is base + BCM, e.g. 512 + 23 = 535).                  */
/* Encoder : A/B on GPIO character device lines (ACT_APP_GPIO_ENC_A/B are BCM  */
/*           line offsets, not sysfs numbers).                                 */
/* Env     : ACT_APP_PWM_DIR/PWM_CHIP/PWM_CH, ACT_APP_PWM_INVERT (default 1),  */
/*           ACT_APP_DIR_INVERT (default 0), ACT_APP_GPIO_ROOT (test hook),    */
/*           ACT_APP_ENC_CHIP, ACT_APP_GPIO_ENC_A/B, ACT_APP_ENC_SIGN,         */
/*           ACT_APP_ENC_CPR, ACT_APP_USE_ENCODER.                             */
/* ------------------------------------------------------------------------- */
static const char *ACT_Env(const char *name, const char *dflt)
{
    const char *v = getenv(name);
    return (v != NULL && v[0] != '\0') ? v : dflt;
}

static int ACT_EnvInt(const char *name, int dflt)
{
    const char *v = getenv(name);
    char *end = NULL;
    long n;
    if (v == NULL || v[0] == '\0') return dflt;
    n = strtol(v, &end, 10);
    if (end == v || *end != '\0')
    {
        fprintf(stderr, "ACT: ignoring bad value for %s='%s'\n", name, v);
        return dflt;
    }
    return (int)n;
}

static void ACT_EnvFloat(const char *name, float *dst)
{
    const char *v = getenv(name);
    char *end = NULL;
    float f;
    if (v == NULL || v[0] == '\0') return;
    f = strtof(v, &end);
    if (end != v && *end == '\0') *dst = f;
    else fprintf(stderr, "ACT: ignoring bad value for %s='%s'\n", name, v);
}

/* Writes "<val>\n" (what `echo` does; sysfs ignores the newline). */
static int ACT_WriteStr(const char *path, const char *val)
{
    char    buf[48];
    int     len = snprintf(buf, sizeof(buf), "%s\n", val);
    int     fd;
    ssize_t n;
    if (len <= 0 || (size_t)len >= sizeof(buf)) return -1;
    fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    n = write(fd, buf, (size_t)len);
    close(fd);
    return (n == (ssize_t)len) ? 0 : -1;
}

static int ACT_WriteUl(const char *path, unsigned long v)
{
    char buf[32];
    (void)snprintf(buf, sizeof(buf), "%lu", v);
    return ACT_WriteStr(path, buf);
}

/* First line of a small sysfs file, newline stripped. */
static int ACT_ReadStr(const char *path, char *buf, size_t n)
{
    FILE *f = fopen(path, "r");
    if (f == NULL) return -1;
    if (fgets(buf, (int)n, f) == NULL) buf[0] = '\0';
    fclose(f);
    buf[strcspn(buf, "\r\n")] = '\0';
    return 0;
}

/* sysfs attribute written through a kept-open fd: always at offset 0. */
static int ACT_FdWriteUl(int fd, unsigned long v)
{
    char buf[32];
    int  len = snprintf(buf, sizeof(buf), "%lu\n", v);
    if (len <= 0) return -1;
    return (pwrite(fd, buf, (size_t)len, 0) == (ssize_t)len) ? 0 : -1;
}

/* A control line can be left unconnected: set ACT_APP_GPIO_ENABLE/DIR/BRAKE to "none" (or "-1"). */
static int ACT_PinUnused(const char *bcm)
{
    return strcmp(bcm, "none") == 0 || strcmp(bcm, "-1") == 0 || strcmp(bcm, "off") == 0;
}

static const char *ACT_PinEnable(void) { return ACT_Env("ACT_APP_GPIO_ENABLE", "24"); }
static const char *ACT_PinDir(void)    { return ACT_Env("ACT_APP_GPIO_DIR", "23"); }
static const char *ACT_PinBrake(void)  { return ACT_Env("ACT_APP_GPIO_BRAKE", "25"); }
static const char *ACT_PwmDir(void)    { return ACT_Env("ACT_APP_PWM_DIR", "/sys/class/pwm/pwmchip0/pwm0"); }

static int ACT_GpioWrite(const char *bcm, int level)
{
    char path[160];
    if (ACT_PinUnused(bcm)) return 0;
    snprintf(path, sizeof(path), "%s/gpio%s/value", ACT_Env("ACT_APP_GPIO_ROOT", "/sys/class/gpio"), bcm);
    return ACT_WriteStr(path, level ? "1" : "0");
}

/* Write only when the level changed (sysfs open/write/close every cycle is wasteful). */
static int ACT_GpioWriteCached(const char *bcm, int level, int8_t *cache)
{
    int want = level ? 1 : 0;
    if (ACT_PinUnused(bcm)) return 0;
    if (*cache == want) return 0;
    if (ACT_GpioWrite(bcm, want) != 0) { *cache = -1; return -1; }
    *cache = (int8_t)want;
    return 0;
}

static int ACT_GpioExportOut(const char *bcm)
{
    const char *root = ACT_Env("ACT_APP_GPIO_ROOT", "/sys/class/gpio");
    char path[160], epath[160], dir[16];
    int  i;

    if (ACT_PinUnused(bcm)) return 0;
    snprintf(path, sizeof(path), "%s/gpio%s/direction", root, bcm);
    if (access(path, W_OK) == 0)
    {
        /* already exported (service restart): leave an output at its current level */
        if (ACT_ReadStr(path, dir, sizeof(dir)) == 0 && strcmp(dir, "out") == 0) return 0;
    }
    else
    {
        snprintf(epath, sizeof(epath), "%s/export", root);
        (void)ACT_WriteStr(epath, bcm);
        for (i = 0; i < 20 && access(path, W_OK) != 0; i++) usleep(50000);   /* udev permissions */
    }
    if (ACT_WriteStr(path, "low") != 0)          /* out + level 0 in one write: safe state */
    {
        fprintf(stderr, "ACT: GPIO %s: cannot set direction (%s) - %s missing/unwritable; "
                        "sysfs numbers are base + BCM on kernel >= 6.6 (cat /sys/class/gpio/gpiochip*/label)\n",
                bcm, strerror(errno), path);
        return -1;
    }
    return 0;
}

/* Close any fds left from a previous (failed) open so repeated retries cannot leak. */
static void ACT_PwmCloseFds(ACT_Motor_t *m)
{
    if (m->pwm_fd_period >= 0) close(m->pwm_fd_period);
    if (m->pwm_fd_duty >= 0) close(m->pwm_fd_duty);
    m->pwm_fd_period = m->pwm_fd_duty = -1;
}

/* pwmN only appears after writing N to pwmchipX/export. */
static int ACT_PwmExport(const char *pwmdir)
{
    char path[160];
    int  i;

    snprintf(path, sizeof(path), "%s/period", pwmdir);
    if (access(path, W_OK) == 0) return 0;                      /* already exported */

    snprintf(path, sizeof(path), "%s/export", ACT_Env("ACT_APP_PWM_CHIP", "/sys/class/pwm/pwmchip0"));
    if (ACT_WriteStr(path, ACT_Env("ACT_APP_PWM_CH", "0")) != 0)
    {
        fprintf(stderr, "ACT: PWM export failed (%s): %s - is dtoverlay=pwm enabled in /boot/firmware/config.txt "
                        "(or /boot/config.txt)? chip path wrong? set ACT_APP_PWM_CHIP / ACT_APP_PWM_CH\n",
                path, strerror(errno));
        return -1;
    }
    snprintf(path, sizeof(path), "%s/period", pwmdir);
    for (i = 0; i < 20; i++)                                    /* up to ~1 s for udev permissions */
    {
        if (access(path, W_OK) == 0) return 0;
        usleep(50000);
    }
    fprintf(stderr, "ACT: PWM channel exported but %s not writable (check ACT_APP_PWM_DIR)\n", path);
    return -1;
}

/* Duty (ns, as written to the sysfs file) that holds the line at the STOP level. */
static unsigned long ACT_PwmStopNs(const ACT_Motor_t *m)
{
    return (m->pwm_invert && m->pwm_sw_invert) ? m->pwm_period_ns : 0ul;
}

static int ACT_GpioOpen(ACT_Motor_t *m)
{
    const char *pwmdir   = ACT_PwmDir();
    const char *want_pol = m->pwm_invert ? "inversed" : "normal";
    char path[160], cur[32];
    unsigned long period, cur_period = 0ul;
    int cur_en = 0, cur_pol_ok = 0, already;

    ACT_PwmCloseFds(m);
    m->gpio_cache_en = m->gpio_cache_dir = m->gpio_cache_brk = -1;
    m->pwm_sw_invert = 0;

    if (ACT_GpioExportOut(ACT_PinEnable()) != 0 ||
        ACT_GpioExportOut(ACT_PinDir()) != 0 ||
        ACT_GpioExportOut(ACT_PinBrake()) != 0)
        return -1;

    if (ACT_PwmExport(pwmdir) != 0) return -1;

    period = (unsigned long)(1.0e9 / (double)m->cfg.pwm_freq_hz);
    if (period == 0ul) return -1;
    m->pwm_period_ns = period;

    /* Already running exactly as wanted (service restart)? Then never disable it: a disabled
     * channel drops the pin LOW, which is full speed for an inverted driver input. */
    snprintf(path, sizeof(path), "%s/period", pwmdir);
    if (ACT_ReadStr(path, cur, sizeof(cur)) == 0) cur_period = strtoul(cur, NULL, 10);
    snprintf(path, sizeof(path), "%s/enable", pwmdir);
    if (ACT_ReadStr(path, cur, sizeof(cur)) == 0) cur_en = (cur[0] == '1');
    snprintf(path, sizeof(path), "%s/polarity", pwmdir);
    if (ACT_ReadStr(path, cur, sizeof(cur)) == 0) cur_pol_ok = (strcmp(cur, want_pol) == 0);
    already = (cur_period == period && cur_en && cur_pol_ok);

    snprintf(path, sizeof(path), "%s/period", pwmdir);
    m->pwm_fd_period = open(path, O_WRONLY | O_CLOEXEC);
    snprintf(path, sizeof(path), "%s/duty_cycle", pwmdir);
    m->pwm_fd_duty = open(path, O_WRONLY | O_CLOEXEC);
    if (m->pwm_fd_period < 0 || m->pwm_fd_duty < 0)
    {
        fprintf(stderr, "ACT: cannot open PWM period/duty_cycle under %s: %s\n", pwmdir, strerror(errno));
        ACT_PwmCloseFds(m);
        return -1;
    }

    if (!already)
    {
        snprintf(path, sizeof(path), "%s/enable", pwmdir);
        (void)ACT_WriteStr(path, "0");

        /* duty first (0 is always <= period), then the fixed carrier period, while disabled. */
        if (ACT_FdWriteUl(m->pwm_fd_duty, 0ul) != 0 || ACT_FdWriteUl(m->pwm_fd_period, period) != 0)
        {
            fprintf(stderr, "ACT: cannot program PWM period %lu ns: %s\n", period, strerror(errno));
            ACT_PwmCloseFds(m);
            return -1;
        }

        snprintf(path, sizeof(path), "%s/polarity", pwmdir);
        if (ACT_WriteStr(path, want_pol) != 0 && m->pwm_invert)
        {
            m->pwm_sw_invert = 1;
            fprintf(stderr, "ACT: PWM polarity not writable (%s); using software inversion (duty = period - speed)\n",
                    strerror(errno));
        }
    }

    /* Stop level BEFORE the channel is (re)enabled. */
    if (ACT_FdWriteUl(m->pwm_fd_duty, ACT_PwmStopNs(m)) != 0)
    {
        fprintf(stderr, "ACT: cannot write PWM duty: %s\n", strerror(errno));
        ACT_PwmCloseFds(m);
        return -1;
    }
    if (!already)
    {
        snprintf(path, sizeof(path), "%s/enable", pwmdir);
        if (ACT_WriteStr(path, "1") != 0)          /* ALWAYS on: duty 0 = stop */
        {
            fprintf(stderr, "ACT: cannot enable PWM: %s\n", strerror(errno));
            ACT_PwmCloseFds(m);
            return -1;
        }
    }

    m->gpio_ready = 1;
    return 0;
}

/* Best effort, ignores errors: speed to the STOP level (PWM stays ENABLED), ENABLE low, BRAKE asserted.
 * Used on I/O error and on close. Reads the live polarity so it also works before ACT_GpioOpen ran. */
static void ACT_GpioSafeOff(const ACT_Motor_t *m)
{
    const char *pwmdir = ACT_PwmDir();
    char path[160], buf[32];
    unsigned long period = 0ul, stop_ns;

    snprintf(path, sizeof(path), "%s/period", pwmdir);
    if (ACT_ReadStr(path, buf, sizeof(buf)) == 0) period = strtoul(buf, NULL, 10);
    if (period > 0ul)
    {
        snprintf(path, sizeof(path), "%s/polarity", pwmdir);
        buf[0] = '\0';
        (void)ACT_ReadStr(path, buf, sizeof(buf));
        stop_ns = (m->pwm_invert && strcmp(buf, "inversed") != 0) ? period : 0ul;
        snprintf(path, sizeof(path), "%s/duty_cycle", pwmdir);
        (void)ACT_WriteUl(path, stop_ns);
        snprintf(path, sizeof(path), "%s/enable", pwmdir);
        (void)ACT_WriteStr(path, "1");
    }
    (void)ACT_GpioWrite(ACT_PinEnable(), 0);
    (void)ACT_GpioWrite(ACT_PinBrake(), 0);
}

static int ACT_GpioApply(ACT_Motor_t *m)
{
    ACT_MotorState_t *s = &m->st;
    unsigned long     period = m->pwm_period_ns, active, wire;
    float             d;

    if (ACT_GpioWriteCached(ACT_PinBrake(), !s->braking, &m->gpio_cache_brk) != 0) return -1; /* BRAKE low = brake */
    /* DIR only moves while a direction is commanded, never as a side effect of "stopped". */
    if (s->direction != 0 &&
        ACT_GpioWriteCached(ACT_PinDir(), (s->direction > 0) != (m->dir_invert != 0), &m->gpio_cache_dir) != 0)
        return -1;                                                                              /* high = CCW */
    if (ACT_GpioWriteCached(ACT_PinEnable(), s->enabled, &m->gpio_cache_en) != 0) return -1;

    d = (s->duty_pct > 100.0f) ? 100.0f : (s->duty_pct > 0.0f ? s->duty_pct : 0.0f);
    active = (unsigned long)((double)period * (double)d / 100.0);
    if (active > period) active = period;                          /* duty must stay <= period */
    wire = m->pwm_sw_invert ? period - active : active;
    return ACT_FdWriteUl(m->pwm_fd_duty, wire);                    /* never disables the channel */
}

/* ------------------------------------------------------------------------- */
/* Encoder: quadrature A/B on two GPIO lines, edge events timestamped by the   */
/* kernel (no Linux scheduler jitter). x4 decoding; speed = edges / time      */
/* between the last edge of the previous read and the last edge of this one.  */
/* Edge COUNT comes from the kernel's per-request sequence number, so edges    */
/* lost to a full event buffer still count; only the direction is decoded.     */
/* ------------------------------------------------------------------------- */
static const int8_t ACT_QDelta[16] = { 0, 1, -1, 0,   -1, 0, 0, 1,   1, 0, 0, -1,   0, -1, 1, 0 };

typedef struct
{
    uint32_t n;          /* events read this call             */
    int32_t  net;        /* sum of decoded x4 steps           */
    uint32_t last_seq;
    uint64_t last_ts;
} ACT_EncBatch_t;

static int ACT_EncReadLevels(ACT_Motor_t *m)
{
    struct gpio_v2_line_values v;
    memset(&v, 0, sizeof(v));
    v.mask = 3;
    if (ioctl(m->enc_fd, GPIO_V2_LINE_GET_VALUES_IOCTL, &v) != 0) return -1;
    m->enc_ab = (uint8_t)((((v.bits >> 0) & 1u) << 1) | ((v.bits >> 1) & 1u));   /* line0 = A -> bit1, line1 = B -> bit0 */
    return 0;
}

static void ACT_EncClose(ACT_Motor_t *m)
{
    if (m->enc_fd >= 0) close(m->enc_fd);
    m->enc_fd = -1;
    m->enc_have_ref = 0;
    m->enc_valid = 0;
}

static int ACT_EncOpen(ACT_Motor_t *m)
{
    struct gpio_v2_line_request rq;
    int chip, rc, err;

    chip = open(ACT_Env("ACT_APP_ENC_CHIP", "/dev/gpiochip0"), O_RDONLY | O_CLOEXEC);
    if (chip < 0)
    {
        if (!m->enc_warned) fprintf(stderr, "ACT: encoder: cannot open %s: %s\n",
                                    ACT_Env("ACT_APP_ENC_CHIP", "/dev/gpiochip0"), strerror(errno));
        m->enc_warned = 1;
        return -1;
    }
    memset(&rq, 0, sizeof(rq));
    rq.offsets[0] = (uint32_t)ACT_EnvInt("ACT_APP_GPIO_ENC_A", 17);
    rq.offsets[1] = (uint32_t)ACT_EnvInt("ACT_APP_GPIO_ENC_B", 27);
    rq.num_lines  = 2;
    snprintf(rq.consumer, sizeof(rq.consumer), "%s", "act_motor_enc");
    rq.config.flags = GPIO_V2_LINE_FLAG_INPUT | GPIO_V2_LINE_FLAG_EDGE_RISING |
                      GPIO_V2_LINE_FLAG_EDGE_FALLING | GPIO_V2_LINE_FLAG_BIAS_PULL_UP;
    rq.event_buffer_size = 1024;
    rc  = ioctl(chip, GPIO_V2_GET_LINE_IOCTL, &rq);
    err = errno;
    close(chip);
    if (rc != 0)
    {
        if (!m->enc_warned) fprintf(stderr, "ACT: encoder: cannot request GPIO %u/%u: %s (pins busy? wrong chip?)\n",
                                    (unsigned)rq.offsets[0], (unsigned)rq.offsets[1], strerror(err));
        m->enc_warned = 1;
        return -1;
    }

    m->enc_fd    = rq.fd;
    m->enc_pin_a = rq.offsets[0];
    (void)fcntl(m->enc_fd, F_SETFL, fcntl(m->enc_fd, F_GETFL) | O_NONBLOCK);
    if (ACT_EncReadLevels(m) != 0) { ACT_EncClose(m); return -1; }
    m->enc_have_ref = 0;
    m->enc_valid    = 0;
    m->enc_idle_s   = 0.0f;
    m->omega_filt   = 0.0f;
    m->enc_warned   = 0;
    return 0;
}

static void ACT_EncIngest(ACT_Motor_t *m, ACT_EncBatch_t *b, const struct gpio_v2_line_event *ev, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
    {
        uint8_t a  = (uint8_t)((m->enc_ab >> 1) & 1u);
        uint8_t bb = (uint8_t)(m->enc_ab & 1u);
        uint8_t hi = (uint8_t)(ev[i].id == GPIO_V2_LINE_EVENT_RISING_EDGE);
        uint8_t nw;

        if (ev[i].offset == m->enc_pin_a) a = hi; else bb = hi;
        nw = (uint8_t)((a << 1) | bb);
        b->net  += ACT_QDelta[(m->enc_ab << 2) | nw];
        m->enc_ab = nw;
        b->n++;
        b->last_seq = ev[i].seqno;
        b->last_ts  = ev[i].timestamp_ns;
    }
}

/* 0 = valid measurement in omega_filt, -1 = none yet / lost.  *lost = events were dropped by the kernel. */
static int ACT_EncFinish(ACT_Motor_t *m, const ACT_EncBatch_t *b, float dt_s, int *lost)
{
    *lost = 0;
    if (b->n > 0u)
    {
        int first = !m->enc_have_ref;

        m->enc_idle_s = 0.0f;
        if (!first)
        {
            uint32_t dseq = b->last_seq - m->enc_ref_seqno;   /* edges since the reference, lost ones included */
            *lost = (dseq != b->n);
            if (b->net > 0) m->enc_dir = 1; else if (b->net < 0) m->enc_dir = -1;
            if (b->last_ts > m->enc_ref_ts_ns && dseq > 0u)
            {
                float span = (float)((double)(b->last_ts - m->enc_ref_ts_ns) * 1e-9);
                float w    = 6.2831853f * (float)dseq / (m->cfg.enc_counts_per_rev * span);
                if (w <= 4.0f * m->cfg.omega_max_rad_s)       /* reject glitch bursts */
                {
                    w *= (float)(m->enc_dir * m->enc_sign);
                    if (m->enc_valid) m->omega_filt += m->cfg.enc_lpf_alpha * (w - m->omega_filt);
                    else { m->omega_filt = w; m->enc_valid = 1; }
                }
            }
        }
        m->enc_ref_seqno = b->last_seq;
        m->enc_ref_ts_ns = b->last_ts;
        m->enc_have_ref  = 1;
        return m->enc_valid ? 0 : -1;
    }

    m->enc_idle_s += dt_s;
    if (m->enc_idle_s > 0.5f)                      /* 0.5 s of real time without an edge */
    {
        m->enc_have_ref = 0;                       /* next edge only seeds the reference */
        if (!m->st.enabled) { m->omega_filt = 0.0f; m->enc_valid = 1; return 0; }   /* really stopped */
        m->enc_valid = 0;
        return -1;                                 /* driven but silent: no FG / stalled shaft -> open-loop */
    }
    return m->enc_valid ? 0 : -1;                  /* fresh enough: hold omega_filt */
}

static int ACT_EncUpdate(ACT_Motor_t *m, float dt_s)
{
    struct gpio_v2_line_event ev[64];
    ACT_EncBatch_t b;
    ssize_t n;
    int     lost = 0, r, iter;

    memset(&b, 0, sizeof(b));
    for (iter = 0; iter < 256; iter++)             /* drain the queue, bounded */
    {
        n = read(m->enc_fd, ev, sizeof(ev));
        if (n > 0) { ACT_EncIngest(m, &b, ev, (size_t)n / sizeof(ev[0])); continue; }
        if (n < 0 && errno == EINTR) continue;
        break;
    }
    if (iter < 256 && n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)
    {
        ACT_EncClose(m);                           /* re-opened by the caller after a back-off */
        return -1;
    }
    r = ACT_EncFinish(m, &b, dt_s, &lost);
    if (lost) (void)ACT_EncReadLevels(m);          /* a dropped edge leaves the other channel's level stale */
    return r;
}

/* ------------------------------------------------------------------------- */
void ACT_MotorInit(ACT_Motor_t *m, const ACT_MotorConfig_t *cfg)
{
    const char *backend = getenv("ACT_APP_BACKEND");

    memset(m, 0, sizeof(*m));
    m->pwm_fd_period = m->pwm_fd_duty = -1;
    m->enc_fd = -1;
    m->gpio_cache_en = m->gpio_cache_dir = m->gpio_cache_brk = -1;
    m->enc_dir = 1;
    if (cfg != NULL) m->cfg = *cfg; else ACT_MotorDefaultConfig(&m->cfg);

    /* Bench overrides, so tuning does not need a rebuild (validated by ACT_ConfigValid). */
    ACT_EnvFloat("ACT_APP_PWM_FREQ_HZ",       &m->cfg.pwm_freq_hz);
    ACT_EnvFloat("ACT_APP_DUTY_MIN_PCT",      &m->cfg.duty_min_pct);
    ACT_EnvFloat("ACT_APP_DUTY_MAX_PCT",      &m->cfg.duty_max_pct);
    ACT_EnvFloat("ACT_APP_RAD_S_PER_DUTY",    &m->cfg.rad_s_per_duty);
    ACT_EnvFloat("ACT_APP_ENC_CPR",           &m->cfg.enc_counts_per_rev);
    m->cfg.use_encoder = (uint8_t)(ACT_EnvInt("ACT_APP_USE_ENCODER", m->cfg.use_encoder) != 0);

    m->pwm_invert = (uint8_t)(ACT_EnvInt("ACT_APP_PWM_INVERT", 1) != 0);   /* driver speed input is inverted */
    m->dir_invert = (uint8_t)(ACT_EnvInt("ACT_APP_DIR_INVERT", 0) != 0);
    m->has_brake  = (uint8_t)!ACT_PinUnused(ACT_PinBrake());
    m->enc_sign   = (int8_t)((ACT_EnvInt("ACT_APP_ENC_SIGN", 1) < 0) ? -1 : 1);
    m->enc_pin_a  = (uint32_t)ACT_EnvInt("ACT_APP_GPIO_ENC_A", 17);

    /* Unknown backend is treated as hardware so it fails loudly, never silently simulates. */
    m->hardware      = backend != NULL && strcmp(backend, "sim") != 0;
    m->backend_valid = !m->hardware || strcmp(backend, "gpio") == 0;

    m->st.simulated = m->hardware ? 0 : 1;
    m->st.status    = ACT_STATUS_NOT_READY;
    m->st.braking   = 1;
    m->st.enabled   = 0;
    m->st.direction = 0;
}

void ACT_MotorClose(ACT_Motor_t *m)
{
    m->st.cmd_omega = m->st.target_omega = 0.0f;
    m->st.duty_pct  = 0.0f;
    m->st.enabled   = 0;
    m->st.braking   = 1;
    if (m->hardware && m->gpio_ready) (void)ACT_GpioApply(m);
    if (m->hardware) ACT_GpioSafeOff(m);   /* even if the last apply failed: never leave the speed line at run level */
    ACT_PwmCloseFds(m);                    /* the PWM channel itself stays enabled at the stop level */
    ACT_EncClose(m);
    m->gpio_ready = 0;
}

uint8_t ACT_MotorSetTarget(ACT_Motor_t *m, float omega_rad_s)
{
    if (!isfinite(omega_rad_s)) return ACT_STATUS_BAD_INPUT;
    m->st.saturated = 0;
    m->cmd_saturated = 0;
    if (omega_rad_s > m->cfg.omega_max_rad_s)       { omega_rad_s = m->cfg.omega_max_rad_s;  m->st.saturated = 1; }
    else if (omega_rad_s < -m->cfg.omega_max_rad_s) { omega_rad_s = -m->cfg.omega_max_rad_s; m->st.saturated = 1; }
    m->cmd_saturated = m->st.saturated;
    m->st.cmd_omega = omega_rad_s;
    return m->st.saturated ? ACT_STATUS_SATURATED : ACT_STATUS_OK;
}

void ACT_MotorStop(ACT_Motor_t *m)
{
    m->st.cmd_omega = 0.0f;
    m->st.saturated = 0;
    m->cmd_saturated = 0;
}

static float ACT_SlewToward(float current, float goal, float max_step)
{
    float d = goal - current;
    if (d > max_step) d = max_step;
    if (d < -max_step) d = -max_step;
    return current + d;
}

uint8_t ACT_MotorStep(ACT_Motor_t *m, float dt_s)
{
    ACT_MotorState_t *s = &m->st;
    const ACT_MotorConfig_t *c = &m->cfg;
    float goal, max_step, drive_omega;
    int   desired_dir, duty_sat = 0;
    /* Real elapsed time, kept even when the control dt is held (gap): the encoder and the timers need it. */
    float raw_dt = (dt_s > 0.0f && dt_s < 1.0e6f) ? dt_s : 0.0f;

    if (!m->backend_valid || !ACT_ConfigValid(c))
    {
        s->status = ACT_STATUS_BAD_INPUT;
        s->enabled = 0; s->braking = 1; s->duty_pct = 0.0f;
        s->target_omega = 0.0f;
        if (m->hardware) ACT_GpioSafeOff(m);   /* the PWM/ENABLE pins keep their last value otherwise */
        return s->status;
    }
    if (!(dt_s > 0.0f) || dt_s > 0.5f) dt_s = 0.0f; /* first sample or scheduler gap: hold */

    if (m->hardware && !m->gpio_ready)
    {
        m->open_retry_s -= raw_dt;
        if (m->open_retry_s > 0.0f)            /* back-off: no export/log storm on a persistent failure */
        {
            s->status = ACT_STATUS_IO_ERROR;
            return s->status;
        }
        if (ACT_GpioOpen(m) != 0)
        {
            m->open_retry_s = 2.0f;
            s->status = ACT_STATUS_IO_ERROR;
            return s->status;
        }
        m->open_retry_s = 0.0f;
        s->status = ACT_STATUS_NOT_READY;
        return s->status; /* first real output on the next wakeup, like the sensor apps */
    }

    /* --- encoder: measure the real speed before controlling --- */
    if (c->use_encoder && m->hardware)
    {
        if (m->enc_fd < 0)
        {
            m->enc_retry_s -= raw_dt;
            if (m->enc_retry_s <= 0.0f && ACT_EncOpen(m) != 0) m->enc_retry_s = 2.0f;
        }
        s->measured = (m->enc_fd >= 0 && ACT_EncUpdate(m, raw_dt) == 0) ? 1 : 0;
        if (s->measured) s->meas_omega = m->omega_filt;
    }
    else
    {
        s->measured = 0;
    }

    /* --- direction handling: never flip DIR at speed; go through zero first --- */
    desired_dir = (s->cmd_omega > c->stop_threshold) ? 1 : (s->cmd_omega < -c->stop_threshold) ? -1 : 0;
    goal = s->cmd_omega;
    if (s->direction != 0 && desired_dir != 0 && desired_dir != s->direction)
    {
        goal = 0.0f; /* decelerate; flip below once the wheel is slow */
    }

    /* --- slew limiter --- */
    max_step        = c->slew_rad_s2 * dt_s;
    s->target_omega = ACT_SlewToward(s->target_omega, goal, max_step);

    if (fabsf(s->target_omega) < c->stop_threshold && fabsf(s->meas_omega) < c->stop_threshold)
    {
        /* stopped (or passing through zero). With a real speed, or in simulation, that is proof enough.
         * Otherwise meas_omega is only a model, so also wait a minimum time before touching DIR. */
        if (desired_dir != s->direction)
        {
            m->dir_hold_s += raw_dt;
            if (s->measured || !m->hardware || m->dir_hold_s >= 3.0f)
            {
                s->direction = (int8_t)desired_dir;
                m->dir_hold_s = 0.0f;
            }
        }
        else m->dir_hold_s = 0.0f;
    }
    else
    {
        m->dir_hold_s = 0.0f;
        if (s->direction == 0) s->direction = (s->target_omega >= 0.0f) ? 1 : -1;
    }

    /* --- output: speed command from |target|; duty 0 (+ brake if wired) when idle --- */
    drive_omega = fabsf(s->target_omega);
    if (drive_omega < c->stop_threshold)
    {
        s->duty_pct = 0.0f;
        s->enabled = 0;
        s->braking = 1;
        m->integral = 0.0f;
    }
    else
    {
        float ff = drive_omega / c->rad_s_per_duty;          /* % duty */
        float u;

        if (c->use_pi && s->measured)
        {
            float error  = drive_omega - fabsf(s->meas_omega);
            float u0     = ff + c->kp * error + m->integral;
            int   sat_hi = (u0 >= c->duty_max_pct);
            int   sat_lo = (u0 <= c->duty_min_pct);

            /* simple anti-windup */
            if (!((sat_hi && error > 0.0f) || (sat_lo && error < 0.0f)))
                m->integral += c->ki * error * dt_s;
            if (m->integral >  c->integral_max) m->integral =  c->integral_max;
            if (m->integral < -c->integral_max) m->integral = -c->integral_max;

            u = ff + c->kp * error + m->integral;
        }
        else if (c->use_pi)
        {
            u = ff + m->integral;        /* encoder lost: hold the integral so the duty does not jump */
        }
        else
        {
            u = ff;
            m->integral = 0.0f;
        }
        duty_sat = (u > c->duty_max_pct);                    /* the setpoint needs more than duty_max */
        s->duty_pct = u;
        if (s->duty_pct < c->duty_min_pct) s->duty_pct = c->duty_min_pct;
        if (s->duty_pct > c->duty_max_pct) s->duty_pct = c->duty_max_pct;
        s->enabled = 1;
        s->braking = 0;
    }
    s->saturated = (m->cmd_saturated || duty_sat) ? 1 : 0;

    /* --- plant: measured if the encoder works, otherwise first-order model --- */
    if (s->measured)
    {
        m->sim_omega = s->meas_omega;
    }
    else
    {
        float model_goal = s->enabled ? (float)s->direction * s->duty_pct * c->rad_s_per_duty : 0.0f;
        /* a wired BRAKE stops faster; without one the wheel only coasts down */
        float tau        = (s->braking && m->has_brake) ? c->sim_tau_s * 0.25f : c->sim_tau_s;
        float a          = (dt_s > 0.0f) ? dt_s / (tau + dt_s) : 0.0f;
        m->sim_omega += a * (model_goal - m->sim_omega);
        s->meas_omega = m->sim_omega;
    }
    if (m->hardware && ACT_GpioApply(m) != 0)
    {
        ACT_GpioSafeOff(m);                /* do not leave the last duty running on an I/O error */
        s->status = ACT_STATUS_IO_ERROR;
        m->gpio_ready = 0;                 /* re-init on a later wakeup */
        m->open_retry_s = 1.0f;
        return s->status;
    }

    s->status = s->saturated ? ACT_STATUS_SATURATED : ACT_STATUS_OK;
    return s->status;
}

uint8_t ACT_MotorSetMode(ACT_Motor_t *m, uint8_t use_pi)
{
    if (use_pi > 1u) return ACT_STATUS_BAD_INPUT;
    if (use_pi == 1u && !m->st.measured) return ACT_STATUS_BAD_INPUT; /* no real encoder yet */
    m->cfg.use_pi = use_pi;
    m->integral   = 0.0f;   /* mode change clears the integral */
    return ACT_STATUS_OK;
}