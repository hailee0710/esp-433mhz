# Bộ điều khiển thông minh 433 MHz & hồng ngoại · Community 1.0 C3

**Dùng trên mạch ESP32-C3 SuperMini (4 MB flash, không PSRAM).** Bản thử nghiệm cộng đồng, gồm quạt 433 MHz, công tắc 433 MHz và học/phát hồng ngoại. Trên web ESP, bạn tự tạo thiết bị, thêm nút, đổi tên và học lệnh; Home Assistant tự đồng bộ các thiết bị và nút đó.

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

Thiết bị RF 433 MHz học tự động cả hai loại mã OOK 433,92 MHz: RAW32 (32 bit, địa chỉ 20 bit, mã nút, bộ đếm, XOR 4 bit tương thích checksum 5/8/9/10 — như quạt, đèn, remote RAW32) và mã cố định 24 bit EV1527/PT2262. Mỗi thiết bị chỉ có tên và loại RF/IR; nút là tên tự do, không bị gán role cố định. Mỗi nút có thể đặt thời gian giữ (hold_ms, tối đa 10000 ms): mạch phát liên tục (lặp đúng mã/frame) trong thời gian đó, phù hợp nút cần giữ 3 giây (ví dụ đảo chiều quạt). Học tối đa 64 nút; mỗi lệnh RF thử cách nhau ít nhất 5 giây. Tín hiệu RF đã phát không chứng minh thiết bị đã chạy. Không hỗ trợ mọi remote cùng tần số.

## Điều khiển hồng ngoại

Dùng module thu phát IR 360° có transistor khuếch đại (bốn LED quanh board, một đầu thu 38 kHz).

| Module IR 360° | ESP32-C3 SuperMini |
| --- | --- |
| VCC | 3V3 |
| GND | GND |
| SND | GPIO1 |
| REC | GPIO2 |

Firmware học thô rồi phát lại nguyên văn, phù hợp TV, điều hòa, quạt đứng, đầu Android và các remote hồng ngoại 38 kHz khác. Mỗi mạch có 32 ô lệnh; tên thiết bị/nút tối đa 32 byte UTF-8. Chọn Học, bấm một lần rồi buông nút trên remote trong 15 giây, thử Gửi rồi chọn Lưu. Có thể thử ngay trước khi lưu. Mỗi lệnh giữ nguyên các khoảng nghỉ giữa các đoạn tới gần 200 ms (tổng tối đa 2 giây), nên remote điều hòa nhiều đoạn vẫn phát lại được. Vì các khoảng nghỉ dưới 200 ms nằm chung một lệnh, khi học chỉ bấm một lần rồi buông; hai lần bấm cách nhau dưới 200 ms sẽ thành một lệnh phát hai lần (nút nguồn có thể bị triệt tiêu). Tín hiệu lặp khi giữ nút được rút gọn còn khung đầu và một khung lặp. Không phát 433 MHz và hồng ngoại cùng lúc. Nếu task thu IR không khởi động được, web báo “IR thu lỗi”, nút Học bị tắt nhưng các lệnh IR đã lưu vẫn Gửi được.

**Lưu ý chân strapping:** GPIO2 là chân strapping của ESP32-C3. Module thu phải ở mức cao khi nghỉ và lúc reset; nếu REC bị kéo thấp lúc reset, mạch sẽ vào chế độ nạp thay vì chạy firmware. Các module thu 38 kHz thường nghỉ mức cao. Nếu module hoặc mạch của bạn nghỉ mức thấp, nối REC sang GPIO0 (chân trống, không strapping), đổi `IR_RX` trong `device/main/board.h` thành `0` rồi build lại. Chưa kiểm chứng trên mạch thật.

Gắn board nằm ngang, nhô ra khỏi tường, cao khoảng 1,6–1,8 m để phủ cả điều hòa trên cao lẫn TV, quạt, đầu Android ở thấp. Không áp sát board vào tường. Nếu phải đặt thấp hơn 1 m, có thể bẻ nhẹ chân LED nghiêng lên khoảng 30°. Module trong ảnh dùng nguồn 3V3 theo nhà bán; nếu LED sáng ngược (sáng khi nghỉ, tắt khi phát), đổi `IR_TX_ACTIVE_LOW` thành `1` trong `device/main/board.h` rồi build lại. Với nguồn 3,3 V, tầm phát dưới 10 m cần thử thực tế. Không tự nâng VCC module lên 5 V khi chưa có mạch chia áp cho chân REC, vì GPIO ESP32-C3 không chịu được 5 V.

## Cài và kiểm tra

1. Mở trang nạp bằng Chrome hoặc Edge trên máy tính. Giữ BOOT khi cấp nguồn, thả BOOT rồi chọn cổng. Nếu dùng công cụ khác, ghi [community-usb.bin](web/firmware/community-usb.bin) từ 0x0. Không nạp lên mạch đang dùng. Không dùng các file Alpha trong lịch sử kho.
2. Bấm RST. Đọc tên đăng nhập và mật khẩu qua nút USB trên trang hoặc gửi K viết hoa vào UART 115200. Mỗi mạch tạo mật khẩu riêng, tên đăng nhập mặc định là `admin` và có thể đổi trong Cài đặt.
3. Kết nối Wi-Fi `VP-Fan-Setup`, mở http://192.168.4.1 và đăng nhập bằng tên đăng nhập / mật khẩu vừa đọc (mặc định `admin`). Chọn Wi-Fi 2,4 GHz nhà bạn trong tab **Cài đặt**. Lưu IP mới để mở từ mạng nhà. Chỉ dùng HTTP trong LAN tin cậy.
4. Trên tab **Thiết bị**, nhấn **+ Thêm thiết bị**, đặt tên và chọn loại RF 433 MHz hoặc Hồng ngoại. Sau đó nhấn **+ Thêm nút** trên thiết bị, đặt tên nút và thời gian giữ (ms, 0 = bấm thường; ví dụ 3000 = giữ 3 giây).
5. Với mỗi nút, chọn **Học**, bấm đúng nút trên remote trong 15 giây. RF tự nhận RAW32 hoặc mã cố định 24 bit (cần hai khung khớp); IR cần bấm một lần rồi buông. Khi ESP nhận đủ khung, xác nhận trong 30 giây bằng **Lưu nút**. Thử **Gửi** rồi mới học tiếp. Có thể **Đổi tên**, đổi thời gian giữ hoặc **Xóa** từng nút/thiết bị.
6. Tab **Cài đặt** có đổi tên đăng nhập (1–32 ký tự ASCII, không dấu cách/dấu hai chấm/nháy kép/gạch chéo ngược) và mật khẩu (ít nhất 10 ký tự chữ, số hoặc ký tự đặc biệt, tối đa 63, không dấu cách), sao lưu/khôi phục và OTA. Tệp `.vpf` phiên bản 3 chứa toàn bộ thiết bị/nút, mã RF/IR và thời gian giữ; không chứa Wi-Fi hay mật khẩu nên đừng chia sẻ tệp. Bản sao `.vpf` cũ (trước c4.0) không tương thích — học lại rồi tạo bản sao mới. OTA thủ công chỉ dùng [community-ota.bin](web/firmware/community-ota.bin) cho ESP32-C3. [Mã kiểm tra SHA-256](web/firmware/SHA256SUMS). Khi nâng cấp từ firmware cũ, dữ liệu role cũ được dọn và bạn cần tạo lại thiết bị/nút rồi học lại (bạn đã đồng ý học lại).
7. Home Assistant dùng tích hợp `smart_controller` 0.5.1: chép thư mục `custom_components/smart_controller/` vào `/config/custom_components/` trên máy chủ HA (hoặc cài qua HACS nếu đã đưa lên nhánh mặc định), khởi động lại HA rồi thêm tích hợp bằng IP, tên đăng nhập và mật khẩu ESP. Thẻ dashboard dùng `custom:smart-controller-card`. Chỉ định `host:` riêng cho từng thẻ nếu có nhiều ESP. HA tự tạo thiết bị/nút theo đúng tên trên web ESP và cập nhật khi bạn thêm, xóa hoặc đổi tên; nút chưa học bị vô hiệu hóa cho tới khi học xong.

## Phát triển

Thư mục device dùng ESP-IDF 5.5. Trên nhánh port/esp32c3 cho ESP32-C3 SuperMini:

```sh
idf.py set-target esp32c3
idf.py build
```

Kiểm tra logic trên host:

```sh
gcc -std=gnu11 -Wall -Wextra -Werror -fsanitize=undefined -I device/main device/tests/test.c -o /tmp/check && /tmp/check
```

Đã build bằng ESP-IDF 5.5 trong Docker. Các tệp trong [web/firmware](web/firmware) là bản prebuilt của nhánh này; tạo lại bằng `esptool merge_bin` từ `device/build/flash_args` và sao `vp_fan_community.bin` thành `community-ota.bin`.
