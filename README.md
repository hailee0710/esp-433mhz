# Quạt thông minh Việt Phương · Community 1.0 C3 beta 3

**Dùng trên mạch ESP32-C3 SuperMini (4 MB flash, không PSRAM).** Bản thử nghiệm cho cộng đồng, gồm quạt 433 MHz, công tắc 433 MHz và học/phát hồng ngoại. Chưa kiểm thử trên quạt thực tế. [Trang nạp USB](https://esp.vietphuong.io.vn/quat/) · [Hướng dẫn tích hợp Home Assistant](https://github.com/phuongtrangpt/fansmart#readme)

## Mạch và remote

CC1101 dùng nguồn 3V3 và GND chung với mạch. Dùng cáp USB có dữ liệu ở cổng COM/UART.

| CC1101 | ESP32-C3 SuperMini |
| --- | --- |
| VCC | 3V3 |
| GND | GND |
| SCK | GPIO4 |
| MOSI | GPIO6 |
| MISO | GPIO5 |
| CS / CSN | GPIO7 |
| GDO0 | GPIO10 |
| GDO2 | GPIO3 |

Hỗ trợ tối đa hai địa chỉ remote quạt. Mỗi quạt có 9 nút gồm Tắt, tốc độ 1–6, Tắt tất cả và Đảo đèn. Chỉ thử với quạt của bạn. Remote cần có khung OOK 433,92 MHz, 32 bit, địa chỉ 20 bit, nút 4 bit, bộ đếm và XOR 4 bit tương thích (5, 8 hoặc 9). Không hỗ trợ mọi remote cùng tần số. Mỗi lệnh thử cách nhau ít nhất 5 giây. Tín hiệu RF đã phát không chứng minh động cơ đã quay.

## Công tắc đèn 433 MHz

Ngoài quạt, ESP học được tối đa 8 nút dùng mã cố định 24 bit EV1527 hoặc PT2262 (OOK 433,92 MHz) — không riêng công tắc đèn mà còn ổ cắm, remote cố định cùng loại. Chọn Học ở mục Công tắc, bấm nút trên remote hai lần, rồi Lưu. Không hỗ trợ rolling code hoặc remote mã hóa.

## Điều khiển hồng ngoại

Dùng module thu phát IR 360° có transistor khuếch đại (bốn LED quanh board, một đầu thu 38 kHz).

| Module IR 360° | ESP32-C3 SuperMini |
| --- | --- |
| VCC | 3V3 |
| GND | GND |
| SND | GPIO1 |
| REC | GPIO2 |

Firmware học thô rồi phát lại nguyên văn, phù hợp TV, điều hòa, quạt đứng, đầu Android và các remote hồng ngoại 38 kHz khác. Mỗi mạch có 32 ô lệnh; tên lệnh tối đa 32 byte UTF-8, đặt sau khi học. Chọn Học, bấm một lần rồi buông nút trên remote trong 15 giây, thử Gửi rồi chọn Lưu. Có thể thử ngay trước khi lưu. Mỗi lệnh giữ nguyên các khoảng nghỉ giữa các đoạn tới gần 200 ms (tổng tối đa 2 giây), nên remote điều hòa nhiều đoạn vẫn phát lại được. Vì các khoảng nghỉ dưới 200 ms nằm chung một lệnh, khi học chỉ bấm một lần rồi buông; hai lần bấm cách nhau dưới 200 ms sẽ thành một lệnh phát hai lần (nút nguồn có thể bị triệt tiêu). Tín hiệu lặp khi giữ nút được rút gọn còn khung đầu và một khung lặp. Không phát 433 MHz và hồng ngoại cùng lúc. Nếu task thu IR không khởi động được, web báo “IR thu lỗi”, nút Học bị tắt nhưng các lệnh IR đã lưu vẫn Gửi được.

**Lưu ý chân strapping:** GPIO2 là chân strapping của ESP32-C3. Module thu phải ở mức cao khi nghỉ và lúc reset; nếu REC bị kéo thấp lúc reset, mạch sẽ vào chế độ nạp thay vì chạy firmware. Các module thu 38 kHz thường nghỉ mức cao. Nếu module hoặc mạch của bạn nghỉ mức thấp, nối REC sang GPIO0 (chân trống, không strapping), đổi `IR_RX` trong `device/main/board.h` thành `0` rồi build lại. Chưa kiểm chứng trên mạch thật.

Gắn board nằm ngang, nhô ra khỏi tường, cao khoảng 1,6–1,8 m để phủ cả điều hòa trên cao lẫn TV, quạt, đầu Android ở thấp. Không áp sát board vào tường. Nếu phải đặt thấp hơn 1 m, có thể bẻ nhẹ chân LED nghiêng lên khoảng 30°. Module trong ảnh dùng nguồn 3V3 theo nhà bán; nếu LED sáng ngược (sáng khi nghỉ, tắt khi phát), đổi `IR_TX_ACTIVE_LOW` thành `1` trong `device/main/board.h` rồi build lại. Với nguồn 3,3 V, tầm phát dưới 10 m cần thử thực tế. Không tự nâng VCC module lên 5 V khi chưa có mạch chia áp cho chân REC, vì GPIO ESP32-C3 không chịu được 5 V.

## Cài và kiểm tra

1. Mở trang nạp bằng Chrome hoặc Edge trên máy tính. Giữ BOOT khi cấp nguồn, thả BOOT rồi chọn cổng. Nếu dùng công cụ khác, ghi [community-usb.bin](web/firmware/community-usb.bin) từ 0x0. Không nạp lên mạch đang dùng. Không dùng các file Alpha trong lịch sử kho.
2. Bấm RST. Đọc mật khẩu qua nút USB trên trang hoặc gửi K viết hoa vào UART 115200. Mỗi mạch tạo mật khẩu riêng.
3. Kết nối VP-Fan-Setup, mở http://192.168.4.1 và đăng nhập admin với mật khẩu vừa đọc. Chọn Wi-Fi 2,4 GHz nhà bạn. Lưu IP mới để mở từ mạng nhà. Chỉ dùng HTTP trong LAN tin cậy.
4. Chọn Học cho một nút, bấm đúng nút remote trong 15 giây. Khi ESP nhận hai khung trùng, xác nhận trong 30 giây. Thử Gửi, kiểm tra quạt rồi mới học tiếp. Khi thay remote, sao lưu và xóa nút của đúng quạt đó trước.
5. Có thể đổi tên, đổi mật khẩu và sao lưu hai quạt thành tệp .vpf trên web ESP. Tệp này chứa mã điều khiển, không chứa mật khẩu mạng. Không chia sẻ tệp. OTA thủ công chỉ dùng [community-ota.bin](web/firmware/community-ota.bin) cho ESP32-C3. [Mã kiểm tra SHA-256](web/firmware/SHA256SUMS). Mã hồng ngoại lưu riêng trong NVS nên không nằm trong tệp .vpf và không mất khi OTA.
6. Home Assistant dùng tích hợp 0.2.12 từ nhánh main qua HACS. Thêm bằng IP, mật khẩu và thẻ custom:vietphuong-fan-card. Chỉ định host riêng cho từng thẻ nếu có nhiều ESP. Tên tùy chọn trên web ESP chỉ áp dụng tại đó. HA có thể hiện cả nút chưa học, các nút này bị ESP từ chối. Sau khi học lệnh IR trên web ESP, các nút IR xuất hiện trong thiết bị "Điều khiển hồng ngoại" của gateway ở lần làm mới tiếp theo; xóa ô IR trên ESP thì nút tương ứng trong HA thành không khả dụng cho tới khi xóa nút đó trong HA.

## Phát triển

Thư mục device dùng ESP-IDF 5.5. Trên nhánh port/esp32c3 cho ESP32-C3 SuperMini:

```sh
idf.py set-target esp32c3
idf.py build
```

Đã build bằng ESP-IDF 5.5 trong Docker, chưa thử trên phần cứng (kể cả phần hồng ngoại). Các tệp trong [web/firmware](web/firmware) là bản prebuilt của nhánh này; tạo lại bằng `esptool merge_bin` từ `device/build/flash_args` và sao `vp_fan_community.bin` thành `community-ota.bin`.
