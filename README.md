<img src="custom_components/vietphuong_fan/brand/logo@2x.png" width="128" alt="Quạt thông minh Việt Phương">

# Quạt thông minh Việt Phương · 0.2.12

Tích hợp Home Assistant cho ESP32-S3 chạy Smart Fan Alpha 2.10 đã học remote. Mỗi ESP quản lý hai quạt. Giữ nguyên lệnh RF, cảm biến, mã định danh và chu kỳ đọc hai giây của 0.2.10. Trạng thái đã gửi lệnh chưa đảm bảo quạt thực sự chạy. Nút đèn đảo trạng thái mỗi lần nhấn.

## Nạp USB cho ESP32-S3 N16R8 mới

**[Tải bộ nạp Alpha 2.10 cho Windows](https://github.com/phuongtrangpt/fansmart/raw/main/firmware/Alpha2.10/Fan-S3-N16R8-Alpha2.10-USB.zip)** · [Xem thư mục firmware](firmware/Alpha2.10/)

Chỉ dùng cho mạch mới. File gộp ghi từ 0x0 và sẽ ghi đè cấu hình Wi-Fi. Không dùng file gộp để cập nhật OTA. Đã kiểm tra checksum, chưa thử trên mạch trắng.

1. Giải nén ZIP. Trên Windows có Python 3.11 hoặc 3.12 và py launcher, đóng các ứng dụng đang dùng COM.
2. Giữ BOOT khi cắm cáp dữ liệu vào COM/UART rồi thả. Chạy `1-Nap-USB.cmd`, nhập đúng cổng COM và gõ `NAP`.
3. Khi ghi xong, bấm RST rồi Enter. Lưu mật khẩu riêng của mạch. Chạy `2-Doc-Key.cmd` nếu cần đọc lại.
4. Kết nối Wi-Fi Fan-S3, mở địa chỉ gateway của mạng này, đăng nhập bằng admin và mật khẩu vừa đọc. Cấu hình Wi-Fi nhà rồi dùng IP mới của ESP trong Home Assistant.

Sơ đồ chân CC1101 và hướng dẫn chi tiết có trong `README.txt` của bộ nạp.

SHA-256 của ZIP `79525e3920ffbe03eed75ff62d20be17afc0567c96c18cd32ade3f588f071a95`

## Cài bằng ZIP trên HAOS

1. Giải nén gói trên máy tính. Chép thư mục vietphuong_fan bên trong custom_components vào /config/custom_components/ qua Samba hoặc Studio Code Server. Nếu chưa có custom_components thì tạo thư mục này. Kiểm tra có /config/custom_components/vietphuong_fan/manifest.json. Không thay thế toàn bộ thư mục custom_components.
2. Khởi động lại Home Assistant.
3. Mở [Thêm tích hợp](https://my.home-assistant.io/redirect/config_flow_start/?domain=vietphuong_fan) hoặc chọn Cài đặt → Thiết bị & dịch vụ → Thêm tích hợp → Quạt thông minh Việt Phương. Nhập IPv4 của ESP và mật khẩu web ESP. Tài khoản mặc định trong tích hợp là admin. Chỉ dùng trong mạng nội bộ tin cậy vì ESP dùng HTTP.
4. Tải lại giao diện. Sửa bảng điều khiển → Thêm thẻ → Quạt thông minh Việt Phương. Có thể dùng thẻ Thủ công với nội dung sau.

```yaml
type: custom:vietphuong-fan-card
```

Nếu có nhiều ESP, thêm dòng host với địa chỉ IPv4 của ESP tương ứng cho từng thẻ. Khi thử, bấm số 1 rồi Tắt trên từng quạt và thử remote để đối chiếu cảm biến.

## Cài bằng HACS

[Thêm kho vào HACS](https://my.home-assistant.io/redirect/hacs_repository/?owner=phuongtrangpt&repository=fansmart&category=integration) → Tải xuống. Hoặc vào HACS → ⋮ → Kho tùy chỉnh, dán https://github.com/phuongtrangpt/fansmart và chọn Integration. Làm tiếp từ bước 2. Chỉ chọn một phương thức cài.

## Nâng cấp và xử lý lỗi

Sao lưu trước khi cập nhật. Giữ cấu hình đã thêm và thẻ hiện tại. Nếu đã khai báo /local/vietphuong-fan-card.js trong Tài nguyên, bỏ mục cũ sau khi xác minh đường dẫn mới hoạt động. Không cần chép file vào www. Nếu thiếu thẻ, tải lại trình duyệt, kiểm tra nhật ký vietphuong_fan và thử thêm tài nguyên JavaScript Module /vietphuong_fan/vietphuong-fan-card.js?v=0.2.11 nếu URL này mở được. Nếu ESP mất kết nối, kiểm tra từ mạng của HA và đảm bảo địa chỉ IP không đổi.
