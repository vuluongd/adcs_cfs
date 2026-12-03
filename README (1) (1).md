# ADCS mode 2 và trạm mặt đất: hướng dẫn sửa đổi từ OBC đến trạm

Hai patch thêm **mode 2 (bám góc đặt từ trạm mặt đất)** vào `adcs_app` trên OBC, rồi cho trạm mặt đất web gửi được lệnh ADCS và chấm điểm bộ điều khiển bằng bài thử bước. Mode 2 dùng **góc quay tương đối**: góc đặt tính từ vị trí thân lúc nhận lệnh, cùng kiểu với bearing của LIGHT_APP ở mode 1.

## Mục lục

1. [Tổng quan](#1-tổng-quan)
2. [Sửa đổi phía OBC (adcs_app)](#2-sửa-đổi-phía-obc-adcs_app)
3. [Sửa đổi phía trạm mặt đất (adcs-web-operator)](#3-sửa-đổi-phía-trạm-mặt-đất-adcs-web-operator)
4. [Gợi ý kịch bản demo](#4-gợi-ý-kịch-bản-demo)
5. [Các kỹ thuật được dùng](#5-các-kỹ-thuật-được-dùng)
6. [Giới hạn và việc còn phải kiểm chứng](#6-giới-hạn-và-việc-còn-phải-kiểm-chứng)

---

## 1. Tổng quan

| Patch | Áp lên | Phạm vi | Nội dung chính |
| --- | --- | --- | --- |
| `adcs_mode2_v2.patch` | `vuluongd/adcs_cfs` main, commit `185f350` (03/12/2026) | 21 file | Mode 2, lệnh `SET_TARGET_ANGLE` (CC 6), HK thêm góc đặt và góc đã quay, 9 unit test mới |
| `ground_station_eval.patch` | `kekhongcuoi/adcs_cfs` main, commit `776ac4f`, thư mục `tools/adcs-web-operator` | 10 file | Sửa lỗi lệch 4 byte, giải mã HK của ADCS, lệnh SET_MODE / SET_PARAMS / SET_TARGET_ANGLE, mô hình 1-DOF trong SIM, trang Đánh giá điều khiển |

```mermaid
flowchart LR
    subgraph GS[Trạm mặt đất]
        A[Trạm web<br/>gửi lệnh qua cmdUtil]
        H[Trạm web<br/>giải mã + đánh giá]
    end
    subgraph OBC[OBC · cFS trên Raspberry Pi]
        B[CI_LAB<br/>nhận UDP cổng 1234]
        C[ADCS_APP<br/>vòng P, mode 0 / 1 / 2]
        D[ACT_APP<br/>vòng PI tốc độ bánh đà]
        F[IMU_APP<br/>gyro Z, góc tích phân]
        G[TO_LAB<br/>gửi UDP cổng 2234]
    end
    E[Bánh đà và thân<br/>động cơ Nidec 24H]
    A --> B --> C -->|SET_WHEEL_SPEED| D -->|PWM| E
    E -->|thân quay| F -->|IMU_DATA 10 Hz| C
    F --> G --> H
```

Đường lệnh: trạm gửi SET_MODE, SET_PARAMS, SET_TARGET_ANGLE; ADCS_APP tính tốc độ bánh đà và gửi SET_WHEEL_SPEED cho ACT_APP. Đường đáp ứng: thân quay, IMU_APP đo góc, ADCS_APP dùng góc đó và TO_LAB gửi nó về trạm để chấm điểm.

**Thứ tự áp:** OBC trước, trạm sau. Trạm vẫn chạy với `adcs_app` chưa vá, nhưng khi đó lệnh `SET_TARGET_ANGLE` và bài thử ở LIVE sẽ bị cFS từ chối (CC 6 không tồn tại).

> [!WARNING]
> Bản `adcs_mode2.patch` gửi trước đó không dùng nữa: nó gọi `fmodf`, mà `adcs_app.so` không link libm, nên cFE báo thiếu symbol và không nạp được app. Bản v2 bỏ hàm đó.

---

## 2. Sửa đổi phía OBC (adcs_app)

Mode 2 dùng lại đúng phép tính của nhánh IMU_HOLD ở mode 1, chỉ thay bearing của LIGHT_APP bằng góc gửi từ trạm. Luật điều khiển P, vùng chết, giới hạn tốc độ và cách gửi lệnh sang ACT_APP giữ nguyên.

### 2.1. Luật điều khiển mode 2

Khi nhận lệnh, app chốt góc IMU hiện tại θ_ref. Mỗi chu kỳ 0,1 s:

```math
\begin{aligned}
\theta_{rel} &= s_{imu}\,(\theta_{imu} - \theta_{ref}) \\
e &= \mathrm{wrap}_{\pi}(r - \theta_{rel}) \\
\omega_{cmd} &= \mathrm{clamp}\big(s_{wheel}\,K_p\,\mathrm{deadband}(e),\ \pm\omega_{lim}\big)
\end{aligned}
```

Trong đó:

- `r`: góc đặt tương đối từ trạm (rad), dương = quay sang phải, |r| ≤ π
- `θ_imu`: góc tích phân `angle_rad` trong IMU_DATA (rad), dương = ngược chiều kim đồng hồ
- `θ_ref`: góc IMU lúc nhận lệnh (rad)
- `s_imu`: `imu_right_sign`, mặc định −1 (quay phải làm góc IMU giảm)
- `s_wheel`: `wheel_sign`, mặc định +1
- `Kp`: mặc định 100 rad/s tốc độ bánh đà trên 1 rad sai số
- `ω_lim`: mặc định 200 rad/s; vùng chết mặc định 0,035 rad (khoảng 2°)

Vì cùng dạng với nhánh IMU_HOLD, hai dấu `wheel_sign` và `imu_right_sign` đã chỉnh đúng cho mode 1 thì mode 2 dùng được luôn.

### 2.2. Thay đổi theo từng file

Đường dẫn tính từ `apps/adcs_app/`.

| File | Thay đổi |
| --- | --- |
| `config/default_adcs_app_fcncode_values.h` | Thêm `SET_TARGET_ANGLE = 6` |
| `fsw/inc/adcs_app_fcncodes.h` | Thêm `ADCS_APP_SET_TARGET_ANGLE_CC` |
| `config/default_adcs_app_msgdefs.h` | Payload mới `{ float AngleRad; }`; HK thêm `TargetAngleRad`, `RelAngleRad` ở cuối gói (HK từ 32 lên 40 byte, các trường cũ giữ vị trí); chú thích Mode thêm giá trị 2 |
| `config/default_adcs_app_msgstruct.h` | Kiểu lệnh `ADCS_APP_SetTargetAngleCmd_t` |
| `fsw/inc/adcs_app_eventids.h` | Event 24 `ANGLE_INF`, 25 `ANGLE_ERR`, 26 `ANGLE_RESET` |
| `fsw/inc/adcs_app_control.h` | Trạng thái `ADCS_CTRL_ANGLE = 4`; trường `imu_counter` trong đầu vào; bộ nhớ `ADCS_Angle_Mem_t`; hằng số ngưỡng nhảy góc 4,4 rad/s và 0,1 rad, góc đặt tối đa π |
| `fsw/src/adcs_app_control.c` | `ADCS_Angle_Reset`, `ADCS_Angle_SetTarget`, `ADCS_Ctrl_StepAngle`; hàm `WrapPi` tự viết, không dùng `fmodf` |
| `fsw/src/adcs_app.h` | Thêm `AngleMem` vào dữ liệu app |
| `fsw/src/adcs_app_loop.c` / `.h` | `SetMode` nhận 0–2 và xoá bộ nhớ mode 2; hàm mới `ADCS_APP_SetTargetAngle`; `OnWakeup` rẽ nhánh mode 2 (không dùng LIGHT_APP); điền 2 trường HK mới |
| `fsw/src/adcs_app_cmds.c` / `.h` | Handler `SetTargetAngleCmd`; câu event của SET_MODE có thêm ANGLE |
| `fsw/src/adcs_app_dispatch.c` | Case CC 6, kiểm tra độ dài lệnh |
| `tests/test_control.c` | 9 test mới cho mode 2 (11–19), gồm mô phỏng vòng kín với quán tính thật |

### 2.3. Hành vi an toàn của mode 2

| Tình huống | Xử lý |
| --- | --- |
| Vào mode 2 bằng SET_MODE 2, chưa có góc đặt | Giữ thân tại chỗ: góc đặt 0, gốc chốt ở mẫu IMU dùng được đầu tiên |
| SET_TARGET_ANGLE khi IMU chưa dùng được (đang hiệu chuẩn, dữ liệu cũ hơn 300 ms) | Từ chối lệnh, tăng bộ đếm lỗi, event 25 |
| SET_TARGET_ANGLE khi đang ở mode 0 hoặc 1 | Tự chuyển sang mode 2 rồi đặt góc |
| Mất IMU giữa chừng | Trạng thái LOST, lệnh tốc độ 0, giữ mục tiêu; IMU về lại thì quay tiếp đến đúng góc cũ |
| Góc IMU nhảy quá 4,4 rad/s × thời gian + 0,1 rad, hoặc `sample_counter` lùi | Coi là RESET_ANGLE hoặc IMU_APP khởi động lại: bỏ mục tiêu, giữ tại chỗ, event 26 |
| \|góc\| > π hoặc không hữu hạn | Từ chối, mục tiêu cũ giữ nguyên |

> [!IMPORTANT]
> Không gửi RESET_ANGLE cho IMU_APP khi đang ở mode 2.

### 2.4. Áp patch, build và kiểm tra

1. Trên nhánh của mình: `git apply adcs_mode2_v2.patch`, rồi commit dưới tên mình.
2. Test bộ điều khiển trên PC, không cần cFE:
   ```bash
   cd apps/adcs_app
   gcc -I fsw/inc tests/test_control.c fsw/src/adcs_app_control.c -lm -o /tmp/t && /tmp/t
   ```
   Kết quả đúng: `ALL PASSED`, vòng kín 90° dừng ở khoảng 88°.
3. Build cFS trên Pi như bình thường và chạy lại `adcs-cfs.service`.
4. Kiểm tra `adcs_app.so` nạp được: log khởi động không có dòng `undefined symbol`.
5. Gửi SET_MODE 2: event `ADCS: mode = ANGLE (holding position)`. Gửi SET_TARGET_ANGLE: event `rotate … deg (+ = right) from current attitude`.

Patch cũng kèm vài file phía mặt đất trong repo chính: `adcs_angle.py`, `adcs_mode.py` nhận giá trị 2, file lệnh cho cmdGui của NASA GroundSystem và mục 5.4 trong `demo/ADCS_Hardware_Test_README.md`. Nhóm dùng trạm web thì có thể bỏ hai script Python khi commit; cFS không phụ thuộc vào chúng.

Bản build EDS không được cập nhật: `adcs_app_eds_dispatch.c` vốn đã thiếu cả SET_MODE và SET_PARAMS từ trước.

---

## 3. Sửa đổi phía trạm mặt đất (adcs-web-operator)

Trước khi vá, trạm đọc sai toàn bộ telemetry thật và không gửi được lệnh điều khiển nào cho ADCS. Patch sửa cả hai, rồi thêm trang chấm điểm bộ điều khiển.

### 3.1. Sửa lỗi lệch 4 byte

Trạm cũ coi header telemetry dài 12 byte. cFE bản Draco mà nhóm dùng có header **16 byte**: 6 byte primary, 6 byte thời gian, 4 byte spare (`default_cfe_msg_hdr_pri.h`). Đọc từ byte 12 nghĩa là mọi trường lệch đi một ô.

| Trường IMU_DATA | Trạm cũ đọc từ byte 12 | Đọc đúng từ byte 16 |
| --- | --- | --- |
| `temp_c` | 0,0037 | 30,5 °C |
| `dt_s` | 30,5 | 0,10 s |
| `valid` | 182 | 1 |
| `simulated` | 0 | 1 |

Số đo trên là cùng một gói bắt từ cFS chạy thật. Hệ quả của lỗi cũ: biểu đồ sai, bộ đếm lệnh ADCS luôn hiện 0, và kiểm tra an toàn trước SET_WHEEL_SPEED đọc nhầm `valid` thành rác nên luôn chặn lệnh. Test cũ của trạm vẫn qua vì chính test cũng dựng gói với header 12 byte.

Sau khi vá, payload đọc từ byte 16. Nếu mission đổi tuỳ chọn header, đặt biến môi trường `ADCS_TLM_HDR_BYTES`.

### 3.2. Thay đổi theo từng file

Đường dẫn tính từ `tools/adcs-web-operator/`.

| File | Thay đổi |
| --- | --- |
| `server.py` | Header 16 byte; gói ACT đổi `pfm_hz` thành `duty_pct` và thêm `control_mode`; giải mã đủ HK của ADCS (32 byte bản gốc, 40 byte có mode 2); danh mục lệnh ADCS mới kèm kiểm tra tham số; mô hình 1-DOF cho SIM; API đánh giá |
| `cfs_link.py` | Cho phép SET_MODE, SET_PARAMS, SET_TARGET_ANGLE ở LIVE; các lệnh này cần ARM, trừ SET_MODE 0; kiểm tra an toàn của lệnh ADCS dựa trên IMU_DATA; tham số cmdUtil lọc bằng regex `--float` / `--uint32` |
| `evaluation.py` (mới) | Ghi một lần chạy bước từ IMU_DATA và tính chỉ tiêu |
| `index.html`, `static/app.js`, `static/app.css` | Trang 06 Đánh giá điều khiển; form cho 3 lệnh ADCS ở trang Điều khiển; trang Telemetry hiện đủ trường HK của ADCS |
| `tests/test_ground_station.py`, `tests/test_connection.py` | Sửa gói thử sang header 16 byte; test giải mã HK |
| `tests/test_evaluation.py` (mới) | Kiểm công thức với hệ bậc hai lý thuyết; thử bước vòng kín trong SIM |
| `README.md` | Mục 8 mô tả trang đánh giá, API và các biến môi trường |

### 3.3. Lệnh ADCS gửi từ trạm

| Lệnh | CC | Tham số | Ở LIVE |
| --- | --- | --- | --- |
| SET_MODE | 4 | `uint32 Mode`: 0 tắt, 1 bám ánh sáng, 2 bám góc đặt | Cần ARM, riêng Mode 0 không cần để luôn dừng được |
| SET_PARAMS | 5 | `float Kp`, `float OmegaLimit` (rad/s), `float DeadbandRad`, `uint32 AllowSimulated` | Cần ARM; form nhập vùng chết bằng độ |
| SET_TARGET_ANGLE | 6 | `float AngleRad`, \|góc\| ≤ π, + = phải | Cần ARM; form nhập bằng độ; cần patch mode 2 trên OBC |

Mọi lệnh nhạy cảm ở LIVE còn cần IMU_DATA mới trong 5 giây với `valid=1`, `status=0`, `simulated=0`. Khi thử trên bàn với backend mô phỏng của cFS, chạy trạm với `ADCS_ALLOW_SIM_TLM=1` để bỏ điều kiện `simulated=0`.

### 3.4. Mô hình SIM

Ở chế độ SIMULATION, trạm có một vòng kín 1-DOF để thử trang đánh giá khi chưa có phần cứng:

- **Bánh đà:** lệnh kẹp ±300 rad/s, slew 60 rad/s², khâu bậc nhất τ = 0,8 s, giống ACT_APP.
- **Thân:** bảo toàn động lượng, tốc độ thân = −J_w / (J_s + J_w) × tốc độ bánh đà, với J_w = 8,6·10⁻⁵ và J_s = 5,6·10⁻³ kg·m² theo báo cáo.
- **Bộ điều khiển:** chạy 10 Hz, cùng luật P với `adcs_app_control.c`, cả mode 1 (nguồn sáng cố định trong phòng) và mode 2.
- Tích phân bước 20 ms. Khi ADCS bật, nhiễu quay theo kịch bản bị tắt để thân chỉ quay do bánh đà.

### 3.5. Chỉ tiêu đánh giá

Một lần chạy: tại t = 0 góc đặt nhảy một bước r. Đáp ứng y(t) = imu_right_sign × (θ_imu(t) − θ_imu(0)), đổi sang độ. Chỉ mẫu IMU có `valid=1` và `status=0` được dùng.

| Chỉ tiêu | Cách tính |
| --- | --- |
| Độ quá điều chỉnh | (đỉnh theo chiều bước − \|r\|) / \|r\| × 100 % |
| Thời gian xác lập | thời điểm y vào và ở lại trong dải ±band (mặc định ±3°) đến hết lần chạy |
| Sai lệch xác lập | trung bình r − y trong cửa sổ cuối (mặc định 5 s) |
| RMSE | căn bậc hai của trung bình (r − y)² trên toàn bộ lần chạy |
| Thời gian lên | từ 10 % đến 90 % của \|r\| |
| Đỉnh, IAE | giá trị và thời điểm đỉnh; tích phân \|r − y\| theo thời gian |

Bảng so sánh giữ 20 lần chạy gần nhất. Mỗi lần xuất được CSV gồm `t`, `r`, `y`, `e`.

API:

| Method | Path | Ý nghĩa |
| --- | --- | --- |
| POST | `/api/eval/start` | `{target_deg, duration_s, band_deg, ss_window_s, send_command, confirm_live}` |
| POST | `/api/eval/stop` | Dừng và tính chỉ tiêu |
| GET | `/api/eval` | Lần đang chạy và danh sách kết quả |
| GET | `/api/eval/run?id=` | Mẫu của một lần chạy |
| GET | `/api/eval/export.csv?id=` | CSV của một lần chạy |

### 3.6. Áp patch và chạy

1. Ở gốc repo fork: `git apply ground_station_eval.patch`.
2. Test:
   ```bash
   cd tools/adcs-web-operator
   python3 -m unittest discover -s tests
   ```
   Kết quả đúng: 26 test, `OK (skipped=1)`.
3. Build cmdUtil một lần: `make` trong `tools/cFS-GroundSystem/Subsystems/cmdUtil`.
4. Chạy trạm:
   ```bash
   ADCS_UPLINK_ENABLED=1 ADCS_CMDUTIL_PATH=<đường dẫn cmdUtil> python3 server.py
   ```
   Mở `http://127.0.0.1:8000`.
5. Cấu hình & kết nối → LIVE → nhập IP Pi và IP máy trạm → Kết nối → Bật telemetry từ Pi.
6. Kiểm tra giải mã: ở trang Telemetry, IMU phải hiện `temp_c` khoảng 30 °C và `dt_s` khoảng 0,1 s. Số nào lạ là header sai.

| Biến môi trường | Mặc định | Ý nghĩa |
| --- | --- | --- |
| `ADCS_UPLINK_ENABLED` | tắt | `1` để mở gửi lệnh thật qua cmdUtil |
| `ADCS_CMDUTIL_PATH` | `~/adcs_cfs/tools/cFS-GroundSystem/Subsystems/cmdUtil/cmdUtil` | Đường dẫn cmdUtil |
| `ADCS_TLM_HDR_BYTES` | `16` | Độ dài header telemetry của cFE |
| `ADCS_ALLOW_SIM_TLM` | tắt | `1` chỉ khi thử trên bàn với backend mô phỏng của cFS |

---

## 4. Gợi ý kịch bản demo

Nên demo theo hai phần: **phần A** chạy trên mô hình trong trạm, luôn chạy được; **phần B** chạy trên bàn xoay thật. Nếu phần cứng trục trặc, phần A vẫn đủ để trình bày luồng lệnh và cách chấm điểm.

### 4.1. Chuẩn bị trước buổi demo

- [ ] Pi đã build cFS với `adcs_mode2_v2.patch`; log khởi động không có `undefined symbol`
- [ ] Máy trạm đã áp `ground_station_eval.patch`, chạy 26 test qua, build xong cmdUtil
- [ ] Pi và máy trạm cùng mạng; biết IP của cả hai
- [ ] Pin sạc đầy; có công tắc ngắt nguồn động cơ trong tầm tay
- [ ] Đánh dấu 0°, 45°, 90° trên bàn xoay để khán giả đối chiếu với màn hình
- [ ] Đã thử trước ít nhất một lần bước 45° trên phần cứng, xác nhận thân quay đúng chiều; xuất sẵn CSV lần thử đó để dự phòng

### 4.2. Phần A: mô hình trong trạm (khoảng 5 phút)

1. Mở trạm ở chế độ SIMULATION, giới thiệu trang Tổng quan: tốc độ góc, góc tích phân, bánh đà, ánh sáng.
2. Điều khiển → ADCS → SET_MODE 1: trạng thái chuyển sang LIGHT, thân quay theo nguồn sáng.
3. SET_PARAMS với Kp = 40, rồi Đánh giá điều khiển → bước 60°, 25 s → Bắt đầu. Chỉ vào đường đáp ứng đang vẽ trực tiếp.
4. Đổi Kp = 100, chạy lại cùng bước. Mở bảng so sánh: Kp cao lên nhanh hơn nhưng vọt lố nhiều hơn.
5. Nếu còn thời gian, thử Kp = 250 để thấy hệ mất ổn định, rồi SET_MODE 0 để dừng.
6. Xuất CSV của một lần chạy.

Số tham khảo từ lần thử trên mô hình (bước 60°, giới hạn 200 rad/s, vùng chết 2°):

| Kp | Quá điều chỉnh | Thời gian xác lập (±3°) | Sai lệch xác lập | RMSE |
| --- | --- | --- | --- | --- |
| 40 | 3,1 % | 4,0 s | −1,9° | 15,7° |
| 100 | 26,6 % | 7,2 s | 1,6° | 14,7° |
| 250 | mất ổn định | — | — | — |

Khi trình bày, nói rõ đây là số của mô hình. Vọt lố ở Kp = 100 chủ yếu do giới hạn gia tốc bánh đà 60 rad/s² trong ACT_APP; sai lệch xác lập khoảng ±2° là do vùng chết 2°.

### 4.3. Phần B: bàn xoay thật (khoảng 7 phút)

1. Cấu hình & kết nối → LIVE → Kết nối → Bật telemetry từ Pi. Chờ trạng thái RECEIVING.
2. Trang Telemetry: chỉ `temp_c` và `dt_s` hợp lý để chứng minh dữ liệu đọc đúng.
3. IMU → RECALIBRATE, giữ yên bàn xoay khoảng 10 s cho đến khi `valid = 1`.
4. ARM 60 giây → ADCS → SET_PARAMS (Kp đã chọn sau lần thử trước).
5. ARM lại → Đánh giá điều khiển → bước 45°, giữ ô "Trạm gửi SET_TARGET_ANGLE" → Bắt đầu. Khán giả nhìn bàn xoay quay tới vạch 45° trong khi đường đáp ứng vẽ trên màn hình.
6. Đọc kết quả: quá điều chỉnh, thời gian xác lập, sai lệch xác lập, RMSE. So với số của mô hình ở phần A.
7. SET_MODE 1 và di chuyển đèn: bàn xoay bám theo nguồn sáng.
8. Kết thúc bằng SET_MODE 0 (không cần ARM): bánh đà dừng.

### 4.4. Phương án dự phòng

| Sự cố | Xử lý |
| --- | --- |
| Không nhận được telemetry | Kiểm tra IP máy trạm trong lệnh Bật telemetry, cổng 2234; tắt NASA GroundSystem nếu đang chiếm cổng |
| Lệnh bị từ chối "cần ARM" | Bấm ARM 60 giây; ARM tự hết sau mỗi lệnh nhạy cảm |
| Bài thử báo "cần IMU_DATA mới" | IMU đang hiệu chuẩn hoặc mất gói; chờ `valid = 1` |
| Thân quay ngược chiều | SET_MODE 0 ngay; đảo `wheel_sign` hoặc `imu_right_sign` sau buổi demo |
| Bánh đà không dừng | Ngắt nguồn động cơ bằng công tắc |
| Phần cứng hỏng hoàn toàn | Quay về phần A; mở CSV đã xuất từ lần thử trước để cho thấy số đo thật |

---

## 5. Các kỹ thuật được dùng

Hệ dùng cấu trúc điều khiển hai vòng chạy trên cFS, kiểm thử theo từng lớp từ hàm C đến cả hệ cFS chạy thật trên PC.

### 5.1. Điều khiển

| Kỹ thuật | Dùng ở đâu | Tác dụng |
| --- | --- | --- |
| Điều khiển phân tầng (cascade) | Vòng ngoài P trong `adcs_app` tính tốc độ bánh đà đặt; vòng trong PI + bù thuận trong `act_app` bám tốc độ đó | Mỗi vòng chỉnh riêng được; vòng trong hấp thụ sai số của động cơ |
| Vùng chết liên tục | `Deadband()` trong `adcs_app_control.c`, mặc định 2° | Không điều khiển quanh vị trí đặt, tránh rung; trừ liên tục nên lệnh không giật ở biên |
| Bão hoà và giới hạn slew | Kẹp ±ω_lim ở ADCS, ±300 rad/s và 60 rad/s² ở ACT | Bảo vệ động cơ; cũng là nguồn chính gây vọt lố khi Kp cao |
| Chống tích phân bão hoà | Kẹp khâu tích phân 20 % duty trong vòng PI của ACT | Tránh vọt lố tốc độ sau khi bánh đà chạm giới hạn |
| Tham chiếu tương đối | Chốt góc IMU lúc nhận lệnh (mode 2), lúc có mẫu ánh sáng (IMU_HOLD) | Không phụ thuộc điểm 0 của IMU, không cần RESET_ANGLE |
| Chuẩn hoá góc về ±π | `WrapPi` | Thân luôn quay theo hướng ngắn nhất |

### 5.2. Ước lượng và bảo vệ dữ liệu

- Tích phân gyro trục Z sau hiệu chuẩn bias, lọc trung vị 3 điểm và lọc thông thấp (trong IMU_APP có sẵn).
- Kiểm tra độ mới và hợp lệ mỗi chu kỳ: dữ liệu quá 300 ms, `valid ≠ 1`, `status ≠ 0` hoặc tốc độ ngoài ±250 °/s thì không dùng.
- Phát hiện góc IMU bị đặt lại: góc nhảy nhanh hơn giới hạn vật lý của gyro hoặc `sample_counter` lùi.
- Suy giảm an toàn: mất nguồn tin cậy thì lệnh tốc độ về 0, không dùng số liệu cũ.

### 5.3. Phần mềm bay cFS

- Mỗi chức năng là một app riêng (IMU_APP, LIGHT_APP, ACT_APP, ADCS_APP), trao đổi qua Software Bus theo kiểu publish/subscribe bằng message ID.
- Lệnh phân biệt bằng function code, kiểm tra độ dài trước khi xử lý; mỗi app có bộ đếm lệnh và bộ đếm lỗi trong HK.
- SCH_LAB phát nhịp 10 Hz đánh thức các app; EVS ghi event cho mọi thay đổi mode, trạng thái và lỗi.
- CI_LAB nhận lệnh UDP cổng 1234; TO_LAB gửi telemetry UDP cổng 2234.
- Thay đổi giữ tương thích: trường HK mới thêm ở cuối gói, CC mới không đổi CC cũ.

### 5.4. Truyền thông và trạm mặt đất

- Gói CCSDS: header primary big-endian, payload little-endian theo máy; header telemetry 16 byte.
- Trạm gửi lệnh qua NASA cmdUtil, không tự đóng gói lệnh.
- Chốt an toàn trên uplink: khoá mặc định (`ADCS_UPLINK_ENABLED`), cửa sổ ARM 60 giây, hộp xác nhận, kiểm tra telemetry mới trước lệnh nhạy cảm, chỉ cho phép tham số dạng số, lệnh dừng luôn mở.
- Đánh giá bước: các chỉ tiêu miền thời gian chuẩn của lý thuyết điều khiển tính trực tiếp từ telemetry.

### 5.5. Kiểm thử

| Lớp | Cách làm | Kết quả |
| --- | --- | --- |
| Hàm điều khiển C | Unit test trên PC, không cần cFE, gồm mô phỏng vòng kín với quán tính thật | Qua hết; bước 90° dừng ở 88,3° |
| Công thức chỉ tiêu | So với công thức giải tích của hệ bậc hai | Quá điều chỉnh sai dưới 0,3 % |
| Build cFS | Build native trên PC với đúng commit cFE/OSAL/PSP của nhóm | `adcs_app` không lỗi, không cảnh báo; phát hiện lỗi `fmodf` khi nạp app |
| Tích hợp | cFS native với backend cảm biến mô phỏng + trạm ở LIVE | Cả 3 lệnh ADCS đến cFS; bài thử ghi 82 mẫu không lỗi |
| Giải mã gói | Bắt gói UDP thật, giải mã ở byte 12 và 16 để so | Xác nhận header 16 byte |
| Giao diện | Trình duyệt không giao diện, chụp trang | Trang đánh giá vẽ đúng, không lỗi JavaScript |

---

## 6. Giới hạn và việc còn phải kiểm chứng

Cả hai patch chưa chạy trên Pi và bàn xoay thật; mọi số đáp ứng hiện có đến từ mô hình.

- [ ] Chiều quay: gửi bước +45° và xác nhận thân quay sang phải; nếu ngược, đảo `wheel_sign` hoặc `imu_right_sign`
- [ ] Đo chỉ tiêu thật với 2–3 giá trị Kp và chọn Kp cho buổi demo
- [ ] Kiểm tra độ trôi góc của gyro trong một lần chạy dài (mode 2 không có tham chiếu tuyệt đối)
- [ ] Xác nhận tần số PWM và hệ số rad/s trên 1 % duty đang dùng trên Pi, vì chúng ảnh hưởng trực tiếp đến đáp ứng

Các giới hạn đã biết:

- Mô hình trong trạm bỏ qua ma sát ổ trục và nhiễu gyro, nên thời gian xác lập và vọt lố thật sẽ khác.
- Thời điểm mẫu ở LIVE lấy theo lúc gói đến trạm, nên trễ mạng làm thời gian xác lập sai vài chục ms; IMU_DATA khoảng 10 Hz nên độ phân giải thời gian là 0,1 s.
- Trang đánh giá chỉ chấm mode 2. Mode 1 cần góc đúng của nguồn sáng để làm tham chiếu, hiện chưa có.
- Bản build EDS của `adcs_app` chưa có các lệnh SET_MODE, SET_PARAMS, SET_TARGET_ANGLE.
- Không gửi RESET_ANGLE cho IMU_APP khi đang ở mode 2.
