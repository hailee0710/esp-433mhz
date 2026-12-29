# Ghi chú esp-433mhz (Bộ điều khiển thông minh)

Nhật ký việc đã làm trong repo này, **mới nhất ở trên**.
Mỗi mục ghi rõ **bối cảnh → đã làm → verify → còn mở**.

---

## 2026-12-29 — Web ESP: sidebar trái dạng cây, mobile drawer, dark mode (c3.7)

**Bối cảnh**: user muốn bỏ 2 tab ngang của web ESP (`device/main/index.html`), thay bằng sidebar trái dạng tree để điều hướng nhanh, hỗ trợ mobile, và thêm giao diện tối.

**Đã làm**:
- `device/main/index.html` viết lại bố cục app shell 2 cột: sidebar trái sticky 264px + vùng nội dung. Cây điều hướng gồm nhóm **Thiết bị** (động theo `/state`: từng thiết bị có nút thu/mở, cây con liệt kê các nút; chấm màu theo loại quạt/công tắc/IR) và nhóm **Cài đặt** (Trạng thái, Wi-Fi 2,4 GHz, Đổi mật khẩu, Sao lưu & khôi phục, Cập nhật OTA, Thông tin thiết bị). Click node thiết bị/nút sẽ chuyển panel, cuộn tới đúng thẻ/hàng và flash outline; click mục Cài đặt sẽ mở `<details>` tương ứng; có active highlight.
- Mobile ≤900px: sidebar thành off-canvas drawer trượt từ trái (nền mờ backdrop, nút ☰ trên topbar, nút ✕ trong sidebar, đóng khi chọn mục/click nền/bấm Esc/resize lên desktop), body khóa cuộn khi mở.
- Dark mode: toàn bộ màu chuyển sang CSS variables (`:root` sáng, `html[data-theme="dark"]` tối), nút chuyển ☾ Tối / ☀ Sáng trên topbar, lưu lựa chọn vào `localStorage` key `vp-fan-theme`, lần đầu tự theo `prefers-color-scheme` và nghe thay đổi hệ thống nếu chưa chọn tay. Script nhỏ trong `<head>` set theme sớm tránh nháy.
- Giữ nguyên toàn bộ ID/hành vi cũ (`#tab-devices`, `#tab-settings`, `#devices`, form/action học-gửi-tên-xóa, upload backup/OTA…); bỏ `role=tablist` và nút tab ngang.
- Bump firmware `1.0.0-community-c3.7` (`board.h`, `CMakeLists.txt`), web `1.0.0-c3.7`, trang nạp `BETA 7`. Build lại Docker `espressif/idf:v5.5` ở `/tmp/c3ui` (`0xf5ca0`, còn 45% trống), tạo lại `web/firmware/community-usb.bin` + `community-ota.bin` + `SHA256SUMS` (tail từ 0x10000 khớp OTA).
- `test_ui.py`: chuyển sang test sidebar tree (mobile mở drawer, chọn nút hiện flash, chọn Cài đặt mở details), kiểm tra dark mode lưu qua reload + toggle lại, thu/mở nhánh thiết bị, layout desktop sidebar luôn hiện không có nút ☰; thêm fallback đường dẫn Chrome hệ thống và stub route `tools/install-button.js` (file này không có trong repo nên test trang nạp vốn fail).

**Verify**: `node --check` JS trong HTML, `py_compile test_ui.py`, host test `gcc ... device/tests/test.c` pass, `test_ui.py` → `UI_OK` (Playwright cài tạm trong `/tmp/opencode/pwvenv`, chạy Chrome `/usr/sbin/google-chrome-stable`), ảnh chụp desktop sáng/tối + mobile drawer kiểm tra ổn, `scrollWidth <= viewport` ở 360/390/768/1240.

**Đã nạp (2026-12-29)**: nạp `vp_fan_community.bin` (`a8900656…`) qua Docker `--device=/dev/ttyACM1` vào cả `ota_0` 0x10000 và `ota_1` 0x1d0000, hash verified; đọc log boot xác nhận `App version: 1.0.0-community-c3.7`, boot từ `0x1d0000`; HTTP `192.168.5.87/state` trả 401 (thiết bị sống), NVS/cấu hình giữ nguyên.

## 2026-12-29 — Thiết bị/nút động, đổi tên, web 2 tab, bỏ thương hiệu, HA 0.3.1

**Bối cảnh**: user muốn đổi tên nút quạt (cả HA và web ESP), tự tạo thiết bị/nút riêng (nút + tạo thiết bị theo tên + loại điều khiển, rồi + thêm nút trong thiết bị), sửa firmware/web, bỏ hết thương hiệu cũ khỏi giao diện, chia web thành các tab như Thiết bị/Cài đặt.

**Đã làm**:
- **Firmware C3 (`1.0.0-community-c3.6`)**: thêm `device/main/layout.h` (blob NVS `layout`, tối đa 48 thiết bị/64 nút, tên 32 byte UTF-8) gồm 3 loại `fan`/`switch`/`ir`. Action mới `adddev:<type>:<name>`, `addbtnfan:<dev>:<role>:<name>`, `addbtn:<dev>:<name>`, `namedev:<id>:<name>`, `namebtn:<id>:<name>`, `deldev:<id>`, `delbtn:<id>`. Giữ nguyên các action học/gửi cũ (`learn_/tx_/learnsw_/txsw_/learnir_/txir_/save/saveir/savesw/cancel`). `/state` trả thêm `devices:[{id,name,type,fan,buttons:[{id,name,slot,role?,learned}]}]` (dùng heap 16 KB thay buffer stack 2 KB). Fan tối đa 2 thiết bị (mỗi thiết bị 9 role), switch 8 slot, IR 32 slot. Xóa thiết bị/nút xóa luôn mã dưới NVS; đổi tên fan đồng bộ `Profiles.names`; đổi tên IR đồng bộ `IrSlots.name`; thêm tên IR vào `IrSlots` khi lưu `saveir`. Không có blob `layout` thì tự migrate các mã đã học (fan/switch/IR) thành thiết bị/nút (mạch mới tinh vẫn rỗng); restore `.vpf` tự bổ sung thiết bị/nút quạt còn thiếu. Web mới `device/main/index.html`: 2 tab **Thiết bị** / **Cài đặt**, không còn thương hiệu cũ, nút "+ Thêm thiết bị", form tạo thiết bị, "+ Thêm nút", học/gửi/đổi tên/xóa, sao lưu/OTA/Wi-Fi/mật khẩu; bước backup/restore đổi tên file `fans.vpf`, Basic realm "Device". Backup `.vpf` v2 (`BackupHeader` magic SGB2 + Profiles + Switches + IrSlots + Layout + từng `BackupFrame` kèm mảng xung) stream bằng chunk qua `/backup`, restore stream qua `/restore` (validate toàn bộ rồi ghi staging `tir%d`, promote sang `ir%d` + meta/layout/profiles+switches trong lock); vẫn nhận file `.vpf` cũ chỉ có `Profiles` (gọi `sync_layout_with_profiles`).
- **Home Assistant `0.3.1`** (`custom_components/vietphuong_fan/`): `normalize_devices()` đọc mảng `devices` (có fallback firmware cũ), `button.py`/`sensor.py` tạo entity động, `sync_registries()` dọn entity/device cũ và tạo/ cập nhật HA device theo layout, `__init__.py` phát hiện layout đổi (kể cả tên) và `async_schedule_reload` để đồng bộ; thuộc tính `vietphuong_device_id/device_name/device_type/button_name/slot/role/learned`. Card `vietphuong-fan-card.js` viết lại render động mọi thiết bị/nút, tên lấy từ ESP, fan vẫn có trạng thái/rotor/speed; cache-buster `?v=0.3.1`. Manifest/HACS/README/web installer đổi tên hiển thị "Bộ điều khiển thông minh".
- **Tài liệu/test**: cập nhật README, web/index.html, web/manifest.json (`1.0.0-c3.6`), `device/tests/test.c` thêm test `layout.h` (validate/compact/tên/role/slot), cập nhật `test_ui.py` cho UI mới.

**Review fixes (sau review)**: (1) restore stream ghi `tir0..31` staging, validate hết file rồi mới promote sang `ir%d` + metadata trong 1 lần lock; lỗi/byte thừa chỉ xóa staging, không đụng dữ liệu cũ; đặt cờ `restoring` chặn action khi đang restore, dọn staging lúc boot. (2) `valid_layout_name()` dùng `memchr(s,0,LAYOUT_NAME_LEN)` trước khi duyệt byte, hết đọc quá mảng 33 byte. (3) HA `sync_registries()` migrate registry 0.2.12 (`tx_/txir_/1_speed/_1/_2/_ir`) và legacy 0.3.0 (`legacy_...`) sang ID mới bằng `new_unique_id`/`device_id`/`new_identifiers`, giữ entity_id, area, tên tự đặt và device registry ID; fallback firmware cũ giữ đúng ID kiểu 0.2.12. (4) backup snapshot metadata dưới lock rồi đọc từng frame + gửi ngoài lock (cờ `backing_up` chặn action); background task không còn bị chặn bởi network. (5) `GatewayButton.available` = coordinator available AND learned. (6) `get_layout(coordinator)` cache snapshot/index theo identity dữ liệu coordinator. (7) Card sắp xếp nút tốc độ theo `role` (1..6). (8) `layout_alloc_id()` bỏ qua ID đang dùng, vòng hết 65535 ID rồi trả 0 (caller báo hết ID). (9) web/index.html BETA 6 khớp c3.6. (10) Fix boot crash: `migrate_layout()` từng đặt `Layout` 4.3 KB trên stack main task 8 KB gây `Stack protection fault` ngay sau khi start WiFi; chuyển `Layout` heap + nạp blob `layout` trực tiếp vào biến toàn cục, không còn local `Layout` trong `app_main`/`migrate_layout`; build lại và nạp lại C3, xác nhận boot + WiFi/web chạy. Host test chạy ASan/UBSan pass; test stub migrate registry 0.2.12/legacy/real pass; build lại Docker C3 `0xf1cf0` (46% trống) và cập nhật lại prebuilt + SHA256SUMS.

**Verify**: `gcc ... device/tests/test.c` pass (`TESTS_OK`); build Docker `espressif/idf:v5.5` sạch (C3), tạo `web/firmware/community-usb.bin` + `community-ota.bin` + `SHA256SUMS` (tail từ 0x10000 khớp OTA); `py_compile` các file HA và `node --check` JS/UI pass. **Chưa chạy** browser test (`test_ui.py` cần Playwright + Chrome, máy này không có) và **chưa nạp** firmware lên mạch thật.

**Còn mở**: nạp `web/firmware/community-ota.bin` qua OTA (hoặc USB) lên C3 để kiểm tra thực tế: tạo/xóa/đổi tên thiết bị/nút, học lại/ gửi, HA đồng bộ device/entity. Lưu ý migration: mạch đang có mã fan/IR/switch cũ sẽ hiện thành thiết bị/nút sau OTA; nếu muốn rỗng thì xóa thiết bị. Backup `.vpf` v2 đã gồm toàn bộ layout/switch/IR; không chứa Wi-Fi/mật khẩu.

## 2026-12-29 — Học remote quạt trên C3: checksum 0xA + layout nút 5 bit/counter 3 bit

**Bối cảnh**: C3 đã nhận CC1101, khung RF nhận đủ `n=66`, dài ~40.5 ms nhưng `decode()` trả `proto=0` nên học fan luôn timeout.

**Chẩn đoán 1**: log serial debug (build tạm `/tmp/c3dbg`, xả mảng xung) cho thấy khung RAW32 chuẩn: 32 bit, `unit≈251 µs`, sync ~8000 µs, bit 1 = high 750/low 250. Mã giải ra `0xFCAE76A6`; khi counter tăng thành `0xFCAE76B7` thì checksum cũng đổi `6→7` đúng công thức `next_code()`. Tuy nhiên `(code ^ code>>4 ^ code>>8) & 15 = 0xA`, trong khi `decode()` và `valid_profiles()` chỉ chấp nhận `5`, `8`, `9` → toàn bộ khung bị loại.

**Chẩn đoán 2**: sau khi cho phép `0xA`, học được 6 nút (Tắt, Số 1–5) nhưng học **Số 6 bị báo trùng**. Log toàn bộ khung cho thấy Số 3 và Số 6 khác nhau ở bit7 (bit cao của nibble counter): Số 3 luôn `bit7=1`, Số 6 luôn `bit7=0`, ví dụ Số 3 `FCAE7CF9` (counter 7) → vòng 3 bit thành `FCAE7C8E`; Số 6 `FCAE7C60→71→06` (counter `6→7→0`). Tức remote dùng **mã nút 5 bit (bits 11..7)** + **counter 3 bit (bits 6..4)** + checksum 4 bit; firmware cũ coi bit7 là counter 4 bit nên `same_key()` gộp Số 3/Số 6.

**Đã sửa**: `decode.h` + `fan_state.h` chấp nhận checksum `0xA`; `fan_state.h` thêm `key5()` (checksum 0xA): `same_key()` so bits 11..7, `next_code()` giữ bit7 và tăng counter 3 bit (vẫn giữ nhánh 4-bit cũ cho checksum 5/8/9); README cập nhật; test thêm mã `0xFCAE76A6`, Số 3 `FCAE7CF9` → `FCAE7C8E`, Số 6 `FCAE7C24` → `FCAE7C35`, `!same_key(Số3,Số6)`.

**Review fixes (sau review)**: (1) restore stream ghi `tir0..31` staging, validate hết file rồi mới promote sang `ir%d` + metadata trong 1 lần lock; lỗi/byte thừa chỉ xóa staging, không đụng dữ liệu cũ; đặt cờ `restoring` chặn action khi đang restore, dọn staging lúc boot. (2) `valid_layout_name()` dùng `memchr(s,0,LAYOUT_NAME_LEN)` trước khi duyệt byte, hết đọc quá mảng 33 byte. (3) HA `sync_registries()` migrate registry 0.2.12 (`tx_/txir_/1_speed/_1/_2/_ir`) và legacy 0.3.0 (`legacy_...`) sang ID mới bằng `new_unique_id`/`device_id`/`new_identifiers`, giữ entity_id, area, tên tự đặt và device registry ID; fallback firmware cũ giữ đúng ID kiểu 0.2.12. (4) backup snapshot metadata dưới lock rồi đọc từng frame + gửi ngoài lock (cờ `backing_up` chặn action); background task không còn bị chặn bởi network. (5) `GatewayButton.available` = coordinator available AND learned. (6) `get_layout(coordinator)` cache snapshot/index theo identity dữ liệu coordinator. (7) Card sắp xếp nút tốc độ theo `role` (1..6). (8) `layout_alloc_id()` bỏ qua ID đang dùng, vòng hết 65535 ID rồi trả 0 (caller báo hết ID). (9) web/index.html BETA 6 khớp c3.6. (10) Fix boot crash: `migrate_layout()` từng đặt `Layout` 4.3 KB trên stack main task 8 KB gây `Stack protection fault` ngay sau khi start WiFi; chuyển `Layout` heap + nạp blob `layout` trực tiếp vào biến toàn cục, không còn local `Layout` trong `app_main`/`migrate_layout`; build lại và nạp lại C3, xác nhận boot + WiFi/web chạy. Host test chạy ASan/UBSan pass; test stub migrate registry 0.2.12/legacy/real pass; build lại Docker C3 `0xf1cf0` (46% trống) và cập nhật lại prebuilt + SHA256SUMS.

**Verify**: `gcc ... device/tests/test.c` pass (`TESTS_OK`); build C3 Docker sạch `/tmp/c3rel`; nạp cả `ota_0` @0x10000 và `ota_1` @0x1d0000 (hash verified). **User xác nhận (2026-12-29)**: đã học/lưu Số 6 và các nút thành công, gửi lệnh điều khiển quạt hoạt động. **Còn mở**: rebuild prebuilt `web/firmware/` + bump version khi release.

**Lưu ý**: thiết bị có 2 slot OTA (`ota_0` 0x10000, `ota_1` 0x1d0000); nếu OTA/web đã ghi slot khác thì phải nạp cả hai (hoặc đúng slot trong `otadata`) — nạp mỗi 0x10000 sẽ không đổi bản đang boot. Log USB console dùng UART0 115200; in burst dài/rất nhiều dòng có thể bị drop, nên log debug cần giãn dòng hoặc lọc đúng khung. Debug xả từng khung ngắn `C <mã> n=...` chạy tốt. Ghi chú ghi nhớ: nếu thấy log thay đổi mà hành vi không đổi, kiểm tra `otadata`/slot OTA đang boot và thử `read_flash` so hash.

---

## 2026-12-29 — Fix CC1101 không nhận trên C3: GPIO4-7 mux JTAG + pull-up MISO bị driver SPI ghi đè

**Bối cảnh**: sau khi hàn trực tiếp, đôi lúc đọc đúng `part=0 rev=20` nhưng `RX=0`/rác ngẫu nhiên; nghi tiếp xúc dây nhưng hàn chắc, và trace lại fail ngẫu nhiên ở mọi tốc độ SPI (1 MHz → 50 kHz).

**Nguyên nhân (2 lỗi firmware C3)**:
1. GPIO4-7 trên ESP32-C3 mặc định là chức năng JTAG; `gpio_set_direction/gpio_set_level` **không** chuyển IO MUX về GPIO. `radio_init()` dùng SPI driver cho SCK/MOSI/MISO (driver tự set mux) nhưng **CSN=GPIO7 toggle tay** nên xung CS không tới pad → SPI chập chờn. Cần `gpio_reset_pin(SCK/MOSI/MISO/CSN)` trước khi dùng.
2. `gpio_set_pull_mode(MISO, PULLUP_ONLY)` đặt **trước** `spi_bus_initialize` nên driver SPI ghi đè mất pull-up → `gpio_get_level(MISO)` trong `reg()` đọc sai/random → `ioerr`/tune fail. Phải đặt pull-up **sau** `spi_bus_add_device`.

**Đã sửa**: `device/main/radio.h` `radio_init()`: thêm `gpio_reset_pin` 4 chân, dời `gpio_set_pull_mode(MISO, GPIO_PULLUP_ONLY)` xuống sau khi khởi tạo bus/device.

**Verify**: build Docker (`/tmp/c3fix`), nạp app 0x10000, reset 6 lần liên tiếp đều `RX=1 part=0 rev=20` (trước khi sửa 2/6 lần, còn lại `RX=0`/rác). Trace trước đó với fix đạt 10/10 ở cả 5 tốc độ SPI.

**Còn mở**: chưa rebuild prebuilt `web/firmware/community-{ota,usb}.bin` + `SHA256SUMS`, chưa bump version (board.h/CMakeLists/web/manifest/HA card) — làm khi release. Firmware đang chạy trên mạch là bản build từ fix này (version vẫn `1.0.0-community-c3.3`).

**Bài học**: trên C3, dùng tay GPIO4-7 (JTAG pins) bằng `gpio_set_level` thì luôn `gpio_reset_pin`/`gpio_func_sel` trước; cấu hình pull sau `spi_bus_initialize`.

---

## 2026-12-28 — Kiểm tra CC1101 trên ESP32-C3 SuperMini (chưa nhận, nghi tiếp xúc dây)

**Bối cảnh**: user hàn module CC1101 433 MHz (Ebyte **E07-M1101D-SMA**) vào ESP32-C3 SuperMini theo `board.h`: SCK=GPIO4, MOSI=GPIO6, MISO=GPIO5, CSN=GPIO7, GDO0=GPIO10, GDO2=GPIO3; IR_TX=GPIO1, IR_RX=GPIO2. Cần kiểm tra C3 nhận CC1101 chưa (dùng USB serial native `/dev/ttyACM1`, log boot 115200).

**Pinout module (theo datasheet Ebyte, khớp ảnh tham chiếu seller)**: 1=GND, 2=VCC (3V3), 3=GDO0, 4=CSN, 5=SCK, 6=MOSI, 7=MISO, 8=GDO2. Firmware log in thập phân: `part=0, rev=20` mới đúng (PARTNUM=0x00, VERSION=0x14).

**Kết quả chẩn đoán**:
- Firmware gốc boot báo `RX=0` với giá trị `part/rev` **thay đổi ngẫu nhiên mỗi lần reset**: (0,0), (240,0), (0,15), (30,199)… → không ổn định.
- Build/firmware tạm (bit-bang, `/tmp`, không đụng NVS) dò tất cả hoán vị SCK/MOSI/MISO/CSN trên 13 GPIO: lúc tiếp xúc tốt đọc đúng **SCK=4 MOSI=6 MISO=5 CSN=7, part=0x00, rev=0x14**, ghi/đọc lại thanh ghi 0x0A=0x55 OK → **mapping đúng, chip sống**.
- Monitor lặp SRES + đọc/ghi liên tục: 0/1206 lần OK. MISO đổi trạng thái khi cử động dây (luôn thấp 0,0,0 → thả nổi cao 1,1,1, wait=-1) → **tiếp xúc dây/dupont chập chờn** (nghi nguồn/MISO/CSN hoặc chân header module chưa hàn chuẩn). Có lúc đo module VCC=3.3V, có lúc đo ra 8V (nghi đo nhầm/GND nổi).
- C3 vẫn nuôi module, LED sáng; user xác nhận đã hàn chì chuẩn, còn nghi đầu dupont.

**Đã làm**: đã nạp lại firmware gốc `web/firmware/community-ota.bin` vào 0x10000 (verify 952288 bytes, hash OK), boot log vẫn `RX=0 part=0 rev=0`. Các project chẩn đoán tạm chỉ ở `/tmp/c3diag*`, `/tmp/c3mon` (không commit). Chưa sửa code repo.

**Verify**: flash/lần đọc cuối khớp `board.h`; chờ user **hàn dây trực tiếp** vào module (bỏ dupont) rồi reset kiểm tra lại — kỳ vọng `RX=1 part=0 rev=20` (rev 20 decimal = 0x14).

**Lưu ý vận hành**:
- ESP32-C3 SuperMini dùng USB-Serial/JTAG native (`/dev/ttyACM1`, root/uucp); user không có quyền mở. pkexec popup hay treo → đọc serial/flash qua Docker `espressif/idf:v5.5` có `--device=/dev/ttyACM1` (root trong container đọc được, không cần pkexec).
- **Đừng để DTR=1 khi đóng `/dev/ttyACM1`** (đã từng làm USB CDC control endpoint timeout; rút/cắm lại USB để hồi). Capture raw không toggle DTR/RTS là an toàn.
- Flash app: `python -m esptool --chip esp32c3 --port /dev/ttyACM1 --baud 460800 --before default_reset --after hard_reset write_flash 0x10000 <app.bin>` (NVS/config quạt giữ nguyên). Build trong Docker, copy project sang `/tmp` vì repo trên NTFS.
- Firmware log boot nằm trên USB console (câu `K` vẫn đọc UART0 GPIO20/21 nên gửi K qua USB không có phản hồi — bình thường).

**Còn mở**: chờ user hàn trực tiếp dây vào module rồi reset đọc log. Nếu vẫn `RX=0`, test từng chân/nguồn có kiểm soát (monitor firmware cũ trong `/tmp/c3mon`).
