/* Host test: gcc -I fsw/inc tests/test_control.c fsw/src/adcs_app_control.c -lm -o /tmp/t && /tmp/t */
#include "adcs_app_control.h"
#include <math.h>
#include <stdio.h>

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(void)
{
    ADCS_Ctrl_Params_t p; ADCS_Ctrl_Mem_t m; ADCS_Ctrl_In_t in = {0}; ADCS_Ctrl_Out_t o;
    ADCS_Ctrl_DefaultParams(&p); CHECK(ADCS_Ctrl_ParamsValid(&p)); ADCS_Ctrl_Reset(&m);

    /* 1. chưa có ánh sáng -> 0 */
    ADCS_Ctrl_Step(&p, &m, &in, 0.1f, &o);
    CHECK(o.omega_cmd_rad_s == 0.0f && o.state == ADCS_CTRL_LOST);

    /* 2. ánh sáng bên phải 0.5 rad -> omega dương, đúng Kp*(e-db) */
    in.light_usable = true; in.light_counter = 1; in.bearing_rad = 0.5f; in.imu_usable = true; in.imu_angle_rad = 1.0f;
    ADCS_Ctrl_Step(&p, &m, &in, 0.1f, &o);
    CHECK(fabsf(o.omega_cmd_rad_s - p.kp * (0.5f - p.deadband_rad)) < 1e-3f && o.state == ADCS_CTRL_LIGHT);

    /* 3. mẫu cũ, thân quay phải 0.2 rad (imu giảm 0.2) -> err = 0.3 */
    in.imu_angle_rad = 0.8f;
    ADCS_Ctrl_Step(&p, &m, &in, 0.1f, &o);
    CHECK(fabsf(o.error_rad - 0.3f) < 1e-5f && o.state == ADCS_CTRL_IMU_HOLD);

    /* 4. ánh sáng bên trái -> omega âm */
    in.light_counter = 2; in.bearing_rad = -0.4f;
    ADCS_Ctrl_Step(&p, &m, &in, 0.1f, &o);
    CHECK(o.omega_cmd_rad_s < 0.0f);

    /* 5. vùng chết */
    in.light_counter = 3; in.bearing_rad = 0.02f;
    ADCS_Ctrl_Step(&p, &m, &in, 0.1f, &o);
    CHECK(o.omega_cmd_rad_s == 0.0f);

    /* 6. kẹp */
    {
        ADCS_Ctrl_Params_t hi = p; hi.kp = 300.0f;
        in.light_counter = 4; in.bearing_rad = 1.5f;
        ADCS_Ctrl_Step(&hi, &m, &in, 0.1f, &o);
        CHECK(o.omega_cmd_rad_s == hi.omega_limit_rad_s);
        in.light_counter = 5; in.bearing_rad = -1.5f;
        ADCS_Ctrl_Step(&hi, &m, &in, 0.1f, &o);
        CHECK(o.omega_cmd_rad_s == -hi.omega_limit_rad_s);
    }

    /* 7. mất ánh sáng + IMU còn: giữ tới hold_s rồi về 0 */
    in.light_usable = false;
    int held = 0;
    for (int i = 0; i < 40; i++) { ADCS_Ctrl_Step(&p, &m, &in, 0.1f, &o); if (o.state == ADCS_CTRL_IMU_HOLD) held++; }
    CHECK((held == 19 || held == 20) && o.omega_cmd_rad_s == 0.0f && o.state == ADCS_CTRL_LOST);

    /* 8. mất ánh sáng + mất IMU -> dừng ngay */
    ADCS_Ctrl_Reset(&m);
    in.light_usable = true; in.light_counter = 10; in.bearing_rad = 0.5f;
    ADCS_Ctrl_Step(&p, &m, &in, 0.1f, &o);
    in.light_usable = false; in.imu_usable = false;
    ADCS_Ctrl_Step(&p, &m, &in, 0.1f, &o);
    CHECK(o.omega_cmd_rad_s == 0.0f && o.state == ADCS_CTRL_LOST);

    /* 9. chỉ có ánh sáng (IMU hỏng): vẫn chạy P theo bearing */
    ADCS_Ctrl_Reset(&m);
    in.light_usable = true; in.light_counter = 11; in.imu_usable = false;
    ADCS_Ctrl_Step(&p, &m, &in, 0.1f, &o);
    CHECK(o.omega_cmd_rad_s > 0.0f);
    ADCS_Ctrl_Step(&p, &m, &in, 0.1f, &o); /* cùng mẫu, không được nhấp nháy về 0 */
    CHECK(o.omega_cmd_rad_s > 0.0f && o.state == ADCS_CTRL_LIGHT);

    /* 10. mô phỏng vòng kín: thân + bánh đà bảo toàn động lượng, bánh bám lệnh bậc 1 */
    {
        const float Ib = 0.02f, Iw = 0.002f, dt = 0.1f, tau = 0.5f;
        float theta_light = 0.8f, theta = 0.0f, w_body = 0.0f, w_wheel = 0.0f, imu = 0.0f;
        uint32_t n = 0; ADCS_Ctrl_Reset(&m);
        for (int k = 0; k < 600; k++)
        {
            ADCS_Ctrl_In_t i2 = {0};
            i2.imu_usable = true; i2.imu_angle_rad = imu;
            if (k % 2 == 0) { i2.light_usable = true; i2.light_counter = ++n; i2.bearing_rad = theta_light - theta; } /* 5 Hz */
            else { i2.light_usable = true; i2.light_counter = n; i2.bearing_rad = theta_light - theta; }
            ADCS_Ctrl_Step(&p, &m, &i2, dt, &o);
            float w_new = w_wheel + (o.omega_cmd_rad_s - w_wheel) * (dt / tau);
            w_body -= (Iw / Ib) * (w_new - w_wheel);   /* bảo toàn động lượng: bánh + => thân quay ngược (phải) */
            w_wheel = w_new;
            theta += -w_body * dt;                     /* w_body âm = quay phải = theta (phải dương) tăng */
            imu   += p.imu_right_sign * (-w_body * dt);
        }
        printf("closed-loop: residual error %.4f rad (deadband %.3f)\n", (double)(theta_light - theta), (double)p.deadband_rad);
        CHECK(fabsf(theta_light - theta) <= p.deadband_rad + 0.02f);
    }

    /* ---------------- Mode 2: góc tương đối đặt từ trạm mặt đất ---------------- */
    {
        ADCS_Angle_Mem_t a; ADCS_Ctrl_In_t i2 = {0};

        /* 11. vào mode 2 chưa có góc đặt: chốt gốc tại chỗ, sai số 0 */
        ADCS_Angle_Reset(&a);
        i2.imu_usable = true; i2.imu_angle_rad = 1.0f; i2.imu_counter = 100;
        CHECK(!ADCS_Ctrl_StepAngle(&p, &a, &i2, 0.1f, &o));
        CHECK(o.state == ADCS_CTRL_ANGLE && o.error_rad == 0.0f && o.omega_cmd_rad_s == 0.0f);

        /* 12. đặt +0.5 rad (phải) -> omega dương = cùng dấu với ánh sáng bên phải */
        CHECK(ADCS_Angle_SetTarget(&a, 0.5f, 1.0f, 100));
        i2.imu_counter = 101;
        ADCS_Ctrl_StepAngle(&p, &a, &i2, 0.1f, &o);
        CHECK(fabsf(o.error_rad - 0.5f) < 1e-5f && fabsf(o.omega_cmd_rad_s - p.kp * (0.5f - p.deadband_rad)) < 1e-3f);

        /* 13. thân quay phải 0.2 rad (IMU giảm 0.2) -> còn 0.3 */
        i2.imu_angle_rad = 0.8f; i2.imu_counter = 102;
        ADCS_Ctrl_StepAngle(&p, &a, &i2, 0.1f, &o);
        CHECK(fabsf(o.error_rad - 0.3f) < 1e-5f);

        /* 14. góc trái âm -> omega âm; góc ngoài +-pi bị từ chối */
        CHECK(ADCS_Angle_SetTarget(&a, -0.4f, 0.8f, 102));
        i2.imu_counter = 103;
        ADCS_Ctrl_StepAngle(&p, &a, &i2, 0.1f, &o);
        CHECK(o.omega_cmd_rad_s < 0.0f);
        CHECK(!ADCS_Angle_SetTarget(&a, 3.5f, 0.8f, 103) && !ADCS_Angle_SetTarget(&a, NAN, 0.8f, 103));
        CHECK(fabsf(a.target_rad + 0.4f) < 1e-6f); /* lệnh hỏng không đổi mục tiêu cũ */

        /* 15. mất IMU -> dừng nhưng giữ mục tiêu; IMU về -> tiếp tục */
        i2.imu_usable = false;
        for (int k = 0; k < 20; k++) ADCS_Ctrl_StepAngle(&p, &a, &i2, 0.1f, &o);
        CHECK(o.state == ADCS_CTRL_LOST && o.omega_cmd_rad_s == 0.0f);
        i2.imu_usable = true; i2.imu_counter = 125;
        CHECK(!ADCS_Ctrl_StepAngle(&p, &a, &i2, 0.1f, &o));
        CHECK(o.state == ADCS_CTRL_ANGLE && fabsf(o.error_rad + 0.4f) < 1e-5f);

        /* 16. RESET_ANGLE (góc nhảy về 0) -> bỏ mục tiêu, giữ tại chỗ */
        i2.imu_angle_rad = 0.0f; i2.imu_counter = 126;
        CHECK(ADCS_Ctrl_StepAngle(&p, &a, &i2, 0.1f, &o));
        CHECK(o.error_rad == 0.0f && o.omega_cmd_rad_s == 0.0f && a.target_rad == 0.0f);

        /* 17. IMU_APP khởi động lại (counter lùi) -> cũng bỏ mục tiêu */
        CHECK(ADCS_Angle_SetTarget(&a, 0.3f, 0.0f, 126));
        i2.imu_counter = 3;
        CHECK(ADCS_Ctrl_StepAngle(&p, &a, &i2, 0.1f, &o));
        CHECK(a.target_rad == 0.0f);

        /* 18. góc vòng: đặt 170 độ, thân lỡ quay 190 độ -> sai số -20 độ (quay lại ngắn nhất) */
        CHECK(ADCS_Angle_SetTarget(&a, 2.967f, 0.0f, 3));
        a.since_imu_s = 10.0f; /* bỏ qua kiểm tra nhảy góc cho bước giả lập này */
        i2.imu_angle_rad = -3.316f; i2.imu_counter = 4;
        ADCS_Ctrl_StepAngle(&p, &a, &i2, 0.1f, &o);
        CHECK(fabsf(o.error_rad + 0.349f) < 1e-3f);

        /* 19. vòng kín: quay 90 độ sang phải rồi dừng trong vùng chết */
        {
            /* quán tính theo mô hình thật (J_s = 5.6e-3, J_w = 8.6e-5), tau = 0.8 s như ACT_APP */
            const float Ib = 5.6e-3f, Iw = 8.6e-5f, dt = 0.1f, tau = 0.8f;
            float theta = 0.0f, w_body = 0.0f, w_wheel = 0.0f, imu = 0.3f, w_body_max = 0.0f;
            uint32_t n = 0; int resets = 0;
            ADCS_Angle_Reset(&a);
            CHECK(ADCS_Angle_SetTarget(&a, 1.5708f, imu, n));
            for (int k = 0; k < 600; k++)
            {
                ADCS_Ctrl_In_t i3 = {0};
                i3.imu_usable = true; i3.imu_angle_rad = imu; i3.imu_counter = ++n;
                resets += ADCS_Ctrl_StepAngle(&p, &a, &i3, dt, &o);
                if (fabsf(w_body) > w_body_max) w_body_max = fabsf(w_body);
                float w_new = w_wheel + (o.omega_cmd_rad_s - w_wheel) * (dt / tau);
                w_body -= (Iw / Ib) * (w_new - w_wheel);
                w_wheel = w_new;
                theta += -w_body * dt;
                imu   += p.imu_right_sign * (-w_body * dt);
            }
            printf("mode 2 closed-loop: rotated %.2f deg, target 90 deg, peak body rate %.1f deg/s\n",
                   (double)theta * 57.2957795131, (double)w_body_max * 57.2957795131);
            CHECK(resets == 0 && fabsf(1.5708f - theta) <= p.deadband_rad + 0.02f);
        }
    }
    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails != 0;
}
