#ifndef ACT_MOTOR_H
#define ACT_MOTOR_H

#include <stdint.h>
#include "act_status.h"

typedef struct
{
    float omega_max_rad_s;   /* hard clamp on |setpoint|                               */
    float slew_rad_s2;       /* max |d(target)/dt|: the 24H055 dislikes step changes   */
    float pwm_freq_hz;       /* FIXED PWM carrier frequency (speed = duty, not frequency) */
    float duty_min_pct;      /* below this the motor does not start (dead zone)        */
    float duty_max_pct;      /* upper clamp, <= 100                                    */
    float rad_s_per_duty;    /* open-loop map omega = rad_s_per_duty * duty_pct (bench)*/
    float sim_tau_s;         /* simulated wheel time constant                          */
    float stop_threshold;    /* |target| below this => duty 0 (coast; brake only if wired) */
    uint8_t use_pi;          /* 0 = open-loop, 1 = PI + Feedforward */
    float   kp;                 /* % duty per rad/s of error   */
    float   ki;                 /* % duty per rad (integrated) */
    float   integral_max;       /* anti-windup clamp, % duty   */
    uint8_t use_encoder;        /* 1 = read the real A/B encoder on the Pi GPIOs          */
    float   enc_counts_per_rev; /* edges per rev after x4 decoding = 4 x PPR (100 PPR -> 400) */
    float   enc_lpf_alpha;      /* 0.2..0.5, speed filter      */
} ACT_MotorConfig_t;

typedef struct
{
    float   cmd_omega;       /* last setpoint requested                                */
    float   target_omega;    /* after clamp + slew                                     */
    float   meas_omega;      /* measured (encoder) or modelled                         */
    float   duty_pct;        /* speed command 0..100 % (wire polarity handled in the backend) */
    uint8_t status;          /* ACT_STATUS_*                                           */
    uint8_t saturated;       /* setpoint clamped to omega_max, or duty clamped to duty_max */
    uint8_t simulated;
    uint8_t enabled;
    uint8_t braking;         /* stop requested (BRAKE line is driven only if it is wired) */
    int8_t  direction;       /* +1 CCW, -1 CW, 0 stopped                               */
    uint8_t measured;        /* 1 = meas_omega came from the encoder                   */
} ACT_MotorState_t;

typedef struct
{
    ACT_MotorConfig_t cfg;
    ACT_MotorState_t  st;
    int               hardware;      /* 0 = sim, 1 = gpio                              */
    int               backend_valid; /* 0 = unknown backend string                     */
    /* gpio backend handles (unused in sim) */
    int               pwm_fd_period;
    int               pwm_fd_duty;
    int               gpio_ready;
    unsigned long     pwm_period_ns; /* fixed period = 1e9 / cfg.pwm_freq_hz           */
    uint8_t           pwm_invert;    /* 1 = driver speed input is active-low (line HIGH = stop) */
    uint8_t           pwm_sw_invert; /* 1 = kernel polarity not writable: write period - active  */
    uint8_t           dir_invert;    /* 1 = DIR low means CCW                          */
    uint8_t           has_brake;     /* a BRAKE line is wired                          */
    uint8_t           cmd_saturated; /* setpoint was clamped in ACT_MotorSetTarget     */
    int8_t            gpio_cache_en; /* last level written to ENABLE/DIR/BRAKE, -1 = unknown */
    int8_t            gpio_cache_dir;
    int8_t            gpio_cache_brk;
    float             open_retry_s;  /* wait before the next ACT_GpioOpen attempt      */
    float             dir_hold_s;    /* time spent waiting to flip DIR without a real speed */
    /* sim backend state */
    float             sim_omega;
    float             integral;
    /* encoder: quadrature A/B on Pi GPIOs, edge events timestamped by the kernel */
    int               enc_fd;
    uint32_t          enc_pin_a;       /* BCM line offset of channel A                 */
    int8_t            enc_sign;        /* +1 / -1: flip the measured sign without rewiring */
    int8_t            enc_dir;         /* last decoded direction (+1 / -1)             */
    uint8_t           enc_ab;          /* last levels: bit1 = A, bit0 = B              */
    uint8_t           enc_have_ref;    /* a reference edge exists for the speed calc   */
    uint8_t           enc_valid;       /* omega_filt is a valid measurement            */
    uint8_t           enc_warned;      /* open error already printed (no log spam)     */
    uint32_t          enc_ref_seqno;   /* seqno of the last edge already used          */
    uint64_t          enc_ref_ts_ns;   /* its kernel timestamp                         */
    float             enc_idle_s;      /* time since the last edge                     */
    float             enc_retry_s;     /* wait before re-opening the encoder lines     */
    float             omega_filt;
} ACT_Motor_t;

void    ACT_MotorDefaultConfig(ACT_MotorConfig_t *cfg);
void    ACT_MotorInit(ACT_Motor_t *m, const ACT_MotorConfig_t *cfg); /* reads ACT_APP_BACKEND */
void    ACT_MotorClose(ACT_Motor_t *m);                              /* stop, release */
uint8_t ACT_MotorSetTarget(ACT_Motor_t *m, float omega_rad_s);       /* ACT_STATUS_* */
void    ACT_MotorStop(ACT_Motor_t *m);                               /* setpoint 0 */
uint8_t ACT_MotorStep(ACT_Motor_t *m, float dt_s);                   /* call every wakeup */
uint8_t ACT_MotorSetMode(ACT_Motor_t *m, uint8_t use_pi);            /* 0 = open-loop, 1 = PI */

#endif /* ACT_MOTOR_H */