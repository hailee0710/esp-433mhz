# Quạt thông minh Việt Phương · Community 1.0 C3 beta 2

**Dùng trên mạch ESP32-C3 SuperMini (4 MB flash, không PSRAM).** Bản thử nghiệm cho cộng đồng, chưa kiểm thử trên quạt thực tế. [Trang nạp USB](https://esp.vietphuong.io.vn/quat/) · [Hướng dẫn tích hợp Home Assistant](https://github.com/phuongtrangpt/fansmart#readme)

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

## Cài và kiểm tra

1. Mở trang nạp bằng Chrome hoặc Edge trên máy tính. Giữ BOOT khi cấp nguồn, thả BOOT rồi chọn cổng. Nếu dùng công cụ khác, ghi [community-usb.bin](web/firmware/community-usb.bin) từ 0x0. Không nạp lên mạch đang dùng. Không dùng các file Alpha trong lịch sử kho.
2. Bấm RST. Đọc mật khẩu qua nút USB trên trang hoặc gửi K viết hoa vào UART 115200. Mỗi mạch tạo mật khẩu riêng.
3. Kết nối VP-Fan-Setup, mở http://192.168.4.1 và đăng nhập admin với mật khẩu vừa đọc. Chọn Wi-Fi 2,4 GHz nhà bạn. Lưu IP mới để mở từ mạng nhà. Chỉ dùng HTTP trong LAN tin cậy.
4. Chọn Học cho một nút, bấm đúng nút remote trong 15 giây. Khi ESP nhận hai khung trùng, xác nhận trong 30 giây. Thử Gửi, kiểm tra quạt rồi mới học tiếp. Khi thay remote, sao lưu và xóa nút của đúng quạt đó trước.
5. Có thể đổi tên, đổi mật khẩu và sao lưu hai quạt thành tệp .vpf trên web ESP. Tệp này chứa mã điều khiển, không chứa mật khẩu mạng. Không chia sẻ tệp. OTA thủ công chỉ dùng [community-ota.bin](web/firmware/community-ota.bin) cho ESP32-C3. [Mã kiểm tra SHA-256](web/firmware/SHA256SUMS).
6. Home Assistant dùng tích hợp 0.2.11 từ nhánh main qua HACS. Thêm bằng IP, mật khẩu và thẻ custom:vietphuong-fan-card. Chỉ định host riêng cho từng thẻ nếu có nhiều ESP. Tên tùy chọn trên web ESP chỉ áp dụng tại đó. HA có thể hiện cả nút chưa học, các nút này bị ESP từ chối.

## Phát triển

Thư mục device dùng ESP-IDF 5.5. Trên nhánh port/esp32c3 cho ESP32-C3 SuperMini:

```sh
idf.py set-target esp32c3
idf.py build
```

Đã build bằng ESP-IDF 5.5 trong Docker, chưa thử trên phần cứng. Các tệp trong [web/firmware](web/firmware) là bản prebuilt của nhánh này; tạo lại bằng `esptool merge_bin` từ `device/build/flash_args` và sao `vp_fan_community.bin` thành `community-ota.bin`.
