# Ghi chú esp-433mhz (Bộ điều khiển thông minh)

Nhật ký việc đã làm trong repo này, **mới nhất ở trên**.
Mỗi mục ghi rõ **bối cảnh → đã làm → verify → còn mở**.

---

## 2026-12-30 — HA 0.5.2: thêm entity `switch.*` cho từng nút để Google Home hiện công tắc/thiết bị

- Thêm `custom_components/smart_controller/switch.py`: `GatewaySwitch` cho mỗi nút (unique_id `<entry>_dev_<dev>_btn_<btn>_sw`, cùng device_info, name/available như button); `is_on` luôn false, `async_turn_on`/`async_turn_off` đều gọi `txbtn:<id>` (có guard learned/hold như button). `PLATFORMS = ["button","switch"]`, `switch_unique_id()` và `sync_registries` giữ cả unique_id switch; bump manifest/`CARD_VERSION` 0.5.2; AGENTS/README cập nhật.
- Đã copy `custom_components/smart_controller` 0.5.2 sang `hailee-homeserver` (sha 3 file khớp) và cập nhật `configuration.yaml`: bỏ `- button`, giữ `exposed_domains: light, switch, sensor` (backup mới trước khi sửa) để Google Home chỉ nhận switch (không trùng tên với scene button); chưa restart HA. Còn mở: user restart HA, kiểm tra entity `switch.living_room_*` xuất hiện, reconnect/sync Google Home để thấy công tắc trong app.

## 2026-12-30 — HA: expose domain `button` cho Google Assistant (manual Google Home setup)

- Kiểm tra HA server `hailee-homeserver` (`/home/AppData/big-bear-home-assistant/config`): entry `smart_controller` đã thêm (host `192.168.5.87`, username `hailee`), các entity `button.living_room_quat_tran_*` đã có; `google_assistant` config entry source `import`, chỉ có `project_id: hlhs-home` (không có `service_account`, nên action `request_sync` báo `No configuration for request_sync available`).
- Nguyên nhân Google Home không thấy nút mới: `configuration.yaml` `google_assistant.exposed_domains` chỉ có `light`, `switch`, `sensor` — **thiếu `button`** (mặc định HA cũng không gồm `button` dù `expose_by_default: true`).
- Đã backup `configuration.yaml.bak.20261230-115749` rồi thêm dòng `- button` vào `exposed_domains` (diff chỉ 1 dòng). Chưa restart HA. User cần restart HA + nói "Ok Google, sync my devices" (hoặc thêm `service_account` JSON để dùng `google_assistant.request_sync`/`report_state`).

## 2026-12-30 — Mật khẩu 10–63 ký tự (cho ký tự đặc biệt) + đổi username, firmware c4.5, HA 0.5.1

- Firmware `device/main/main.c`: `valid_password` thành ASCII 33..126 (chữ, số, ký tự đặc biệt; không dấu cách), `valid_username` 1..32 ASCII trừ `:` `"` `\`; thêm `username[33]` mặc định `admin` lưu NVS key `user` (fan_cfg/community), `rebuild_auth()` dùng `<username>:<password>`, `auth[160]`/`plain[104]`; action `user:<name>` lưu username + auth; `/state` thêm `user`; 401 body đổi thành `Unauthorized`; UART trả `USER:<name>\r\nKEY:<password>\r\n`.
- Web ESP `device/main/index.html`: mục Cài đặt "Đổi tên đăng nhập và mật khẩu" (input `user` + `pw`, `changeUser()`/`changePassword()`, validate username/password mới, prefill username từ `state.user`, reload sau khi đổi để trình duyệt hỏi lại đăng nhập). Trang nạp `web/index.html`: BETA 13, đọc `USER:` + `KEY:` từ UART, hiển thị `tên / mật khẩu`.
- Version: firmware/web `1.0.0-community-c4.5`, manifest `1.0.0-c4.5`; prebuilt `community-ota.bin` sha `a45cbfeb…`, `community-usb.bin` sha `5e353111…`, `SHA256SUMS`; README/AGENTS cập nhật protocol (BasicAuth username, action `user:`, `/state.user`).
- HA integration `smart_controller` **0.5.1**: `Gateway(hass, host, username, password)` BasicAuth theo username; `config_flow` thêm trường `username` mặc định `admin`, lưu `data.username`; `async_setup_entry` fallback `entry.data.get("username","admin")`; strings/translations/en/vi thêm nhãn username + sửa thông báo `invalid_auth`; `CARD_VERSION`/manifest 0.5.1.
- Verify: host GCC UBSan pass; `py_compile` HA + `node --check` card + JSON load pass; build Docker ESP-IDF 5.5 (`0xf43b0`, 45% trống); flash esptool Docker vào `/dev/ttyACM1` cả `ota_0` 0x10000 + `ota_1` 0x1d0000 (`Hash of data verified`), giữ NVS/Wi-Fi/layout; ESP lên mạng, `192.168.5.87/state` HTTP 401, ping OK. Đã copy toàn bộ `custom_components/smart_controller` 0.5.1 sang `hailee-homeserver:/home/AppData/big-bear-home-assistant/config/custom_components/` qua SSH askpass, 6 file sha khớp local; chưa restart HA.
- **Còn mở**: user restart HA, thêm/cập nhật tích hợp `smart_controller` bằng IP + username + mật khẩu ESP (nếu đã tạo entry cũ không có username thì mặc định `admin`, nên xóa/thêm lại nếu đổi username), thử đổi mật khẩu có ký tự đặc biệt + đổi username trên web ESP, kiểm tra UART đọc `tên / mật khẩu` ở trang nạp.

## 2026-12-30 — Mật khẩu web tối thiểu 10 ký tự, firmware c4.3 build + flash C3

- `device/main/main.c`: thêm `PASS_MIN=10`, `PASS_MAX=63`, `valid_password()` (chữ/số), `set_key()`; đổi action `password:` từ đúng 16 → 10..63 ký tự; boot kiểm tra AP password hợp lệ thay vì `!=16` (giữ nguyên mật khẩu 16 ký tự hiện có); nới `auth[128]`, `key[64]`, `plain[80]`, header auth `h[160]`; in key UART `strlen(key)` thay vì 16 byte.
- `device/main/index.html`: placeholder "Ít nhất 10 chữ hoặc số", `minlength=10 maxlength=63`, regex `{10,63}`, thông báo lỗi mới. `web/index.html`: regex đọc mật khẩu UART `{10,63}`, header BETA 11. `web/manifest.json` + `board.h` + `CMakeLists.txt` bump `c4.3`; README ghi rõ mật khẩu mới ít nhất 10 ký tự (tối đa 63).
- Verify: host test UBSan + ASan/UBSan pass; build Docker ESP-IDF 5.5 trong `/tmp/opencode/c43` sạch (`0xf3b40`, 46% trống); cập nhật `web/firmware/community-ota.bin` (sha `40632824…`), `community-usb.bin` merged 0x0 (sha `b9d5d08d…`), `SHA256SUMS`. Flash Docker esptool vào `/dev/ttyACM1`: ghi cả `ota_0` 0x10000 và `ota_1` 0x1d0000, `Hash of data verified` cả hai, NVS/Wi-Fi/layout giữ nguyên; sau reset ESP lên mạng, `192.168.5.87/state` trả HTTP 401, ping OK.
- **Còn mở**: user thử đổi mật khẩu 10 ký tự trên web ESP và đăng nhập lại bằng mật khẩu mới (cập nhật HA nếu đổi), kiểm tra trang nạp đọc được mật khẩu độ dài khác nhau.

## 2026-12-30 — Đổi tên tích hợp HA generic `smart_controller` (0.5.0), đã push và copy sang HA server

- Đổi tên toàn bộ `vietphuong*` trong tích hợp Home Assistant: thư mục `custom_components/vietphuong_fan/` → `custom_components/smart_controller/`, domain `vietphuong_fan` → `smart_controller`, card `frontend/vietphuong-fan-card.js` → `frontend/smart-controller-card.js` (`custom:smart-controller-card`), thuộc tính entity `vietphuong_*` → `smart_controller_*` (gateway, device_id/name/type, button_id/name, kind, learned, hold_ms, holding, hold_remaining_ms), class `FanConfigFlow` → `SmartControllerConfigFlow`, cache `_vp_layout_cache` → `_layout_cache`.
- Version tích hợp bump `0.5.0` (`manifest.json` + `CARD_VERSION`); manifest `documentation`/`issue_tracker`/`codeowners` trỏ `hailee0710/esp-433mhz` / `@hailee0710`; README, AGENTS, `dashboard-card.yaml`, `web/index.html` (link HACS + hướng dẫn chép thư mục) cập nhật; `vi.json` bỏ chữ "Bộ điều khiển thông minh" trong nhãn mật khẩu. NOTES lịch sử giữ nguyên.
- Kiểm tra: `py_compile` 3 file .py trong `smart_controller`, `node --check` card JS, `json.tool`/`json.load` toàn bộ manifest/strings/translations pass; đã xóa `__pycache__`. Bản copy chuẩn bị tại `/tmp/opencode/ha-smart-controller/smart_controller/` + `smart_controller-0.5.0.zip`.
- **Commit/push**: `20f1286 Rename HA integration to generic smart_controller 0.5.0` trên `origin/port/esp32c3`.
- **Copy sang HA server qua SSH (2026-12-30)**: login `hailee@hailee-homeserver` bằng mật khẩu hỏi qua zenity askpass `~/.local/bin/askpass-ssh.sh` (mật khẩu không in ra/không lưu). HA config nằm ở host path `/home/AppData/big-bear-home-assistant/config` (container Docker `big-bear-home-assistant`, port 8123); trước đó không có `custom_components` và không có config entry `vietphuong_fan`. Đã tar-pipe `smart_controller/` vào `config/custom_components/smart_controller/` (8 file: 4 py/json + strings/translations + frontend JS), `sha256sum` 5 file chính khớp bản local. User `hailee` không thuộc group docker nên restart container cần sudo/UI HA — chưa restart.
- **Còn mở**: restart HA (Settings → System → Restart hoặc `sudo docker restart big-bear-home-assistant`), thêm tích hợp "Bộ điều khiển thông minh" (`smart_controller`) bằng IP + mật khẩu ESP, thẻ `custom:smart-controller-card`, kiểm tra hold/countdown. Các thứ firmware chưa đổi (AP SSID `VP-Fan-Setup`, `vp_fan_community.bin`, header `X-Fan`, localStorage `vp-fan-theme`) vì cần build/nạp lại firmware nếu muốn đổi.

## 2026-12-29 — Nhãn Giữ (ms), theme đen trung tính, trạng thái Wi-Fi (c4.2 / HA 0.4.2)

- Web ESP: ô thời gian giữ khi thêm nút có nhãn cố định **Giữ (ms)** (`label.hold-field`), giữ `step=100`.
- Bảng màu web ESP chuyển hẳn sang đen/trắng/xám trung tính cho cả light/dark (bỏ teal/xanh); dark `--bg #0a0a0a`, `color-scheme: dark`, nút chính trắng chữ đen; badge learned xám, cảnh báo giữ vàng nhạt/đỏ nhạt. Trang nạp `web/index.html` cũng đổi sang đen/trắng/xám; card HA 0.4.2 nền đen `#0a0a0a`, bỏ navy/gold.
- `/state` thêm `wifi` (SSID STA đã cấu hình, escape JSON); thẻ Trạng thái trong Cài đặt thêm ô **Wi-Fi** (`#st-wifi`, rỗng hiển thị "Chưa cấu hình").
- Test UI kiểm tra nhãn `Giữ (ms)`, nền dark `rgb(10, 10, 10)` và `#st-wifi=Hailee`.
- Build Docker C3 sạch (`0xf3af0`, 46% trống), cập nhật prebuilt + `SHA256SUMS`; nạp cả 2 slot OTA, boot log `1.0.0-community-c4.2`, WiFi `192.168.5.87` HTTP 401. Layout `LAY3`/backup v3 giữ nguyên từ c4.1.
- **Phát hành**: commit `dbad09c` (`Generic RF/IR devices with free-form buttons, hold_ms, backup v3, review fixes (c4.2, HA 0.4.2)`) trên `port/esp32c3`, đã push `origin/port/esp32c3` (`34d1bcd..dbad09c`). `origin/main` vẫn là bản cũ `0.2.12` (lịch sử tách nhánh: `main` 1 commit lệch, `port/esp32c3` 13 commit lệch); muốn HACS thấy integration 0.4.2 phải merge/cherry-pick lên `main` hoặc trỏ HACS sang nhánh/release mới, hoặc copy `custom_components/vietphuong_fan/` vào HA server.
- **Còn mở**: tạo lại thiết bị/nút và học mã trên web ESP (layout mới), kiểm chứng giữ 3s nút Đảo chiều trên quạt thật, backup/restore v3 trên mạch, cập nhật HA 0.4.2 và kiểm tra hold/countdown trên HA (`hailee-homeserver` 8123).

---

## 2026-12-29 — Fix review: tx_seq theo id, IR atomic, restore thế hệ, backup max, chặn hold/OTA, HA hold (c4.1)

**Bối cảnh**: review diff bỏ role nêu 1 lỗi cao + 4 trung bình + 1 thấp: tx_seq lẫn sau compact/học lại, lưu IR không nguyên tử, backup vượt giới hạn restore, restore commit một phần khi promote lỗi, restore/OTA chạy được khi đang hold, HA/card không phản ánh trạng thái hold.

**Đã sửa**:
- **tx_seq**: thêm `device/main/tx_seq.h` — map `button_id → counter` (không theo index mảng), prune id không còn trong layout, reset khi học lại (`save_pending_learning` RF/IR), clear khi restore; task hold tăng counter theo `btn_id`. Test host thêm vòng đời học → phát → xóa/compact → phát → học lại.
- **Lưu IR nguyên tử**: thêm `device/main/ir_store.h` (`ir_store_save`) — đọc frame cũ (nếu có), ghi frame mới + blob `layout` rồi `commit` một lần; lỗi ở bất kỳ bước read/write/commit nào thì rollback ghi lại frame cũ/erase và blob layout cũ rồi commit. Main dùng `IrStoreOps` callback; test host mock NVS fault-injection ở 4 vị trí (read, write frame, write layout, commit).
- **Backup/restore đồng bộ + nguyên tử**: thêm `backup_format.h` với `BACKUP_MAGIC/BACKUP_VERSION/BACKUP_MAX_SIZE` (= header + Layout + 64×(BackupFrame+1024×4) = 267348 byte), dùng chung cho tạo và nhận backup; test host kiểm tra biên. Thêm `Layout.ir_gen` (`LAY3`, magic mới): frame IR lưu key `ir<gen>_<btn_id>`. Restore ghi toàn bộ frame vào thế hệ gen mới (không đụng gen cũ), validate hết rồi mới gọi `ir_store_activate` swap blob `layout` + commit; nếu lỗi thì rollback layout cũ, xóa key gen mới (test host fault-injection ở bước ghi layout và commit); thành công mới xóa key gen cũ, clear `tx_seq`, cập nhật RAM.
- **Chặn restore/OTA khi hold**: thêm `app_flags.h` (`restoring/backing_up/ota_busy`), `tx_hold_active/btn/end` chuyển sang `tx_test.h`. `receive_restore` kiểm tra `restoring||backing_up||tx_hold_active||ota_busy` trước khi nhận body; `ota_web.h` kiểm tra `tx_hold_active/restoring/backing_up/ota_busy`, set `ota_busy` trong lúc OTA và reset nếu lỗi; `action()` từ chối khi `ota_busy`; `send_backup` từ chối khi `restoring||ota_busy`.
- **Home Assistant 0.4.1 / card**: `button.py` thêm `vietphuong_holding`, `vietphuong_hold_remaining_ms`, guard `async_press` khi ESP đang hold; card đọc dữ liệu coordinator, khóa tất cả nút khi có hold, đổi badge thành đếm ngược giây `Ns` và tô trạng thái `holding`; bump `CARD_VERSION`/manifest/README 0.4.1.
- **Test UI**: thêm flow IR đầy đủ (tạo thiết bị IR, nút giữ 1s, học, lưu kind IR, gửi hold); giữ flow RF/sidebar/mobile/dark.
- **Phiên bản/build**: firmware `1.0.0-community-c4.1`, web `1.0.0-c4.1`, trang nạp `BETA 9`; build Docker C3 sạch (`0xf38e0`, 46% trống); cập nhật prebuilt + `SHA256SUMS`; nạp cả 2 slot OTA, boot log `1.0.0-community-c4.1`, HTTP 401.

**Verify**: host GCC UBSan + ASan/UBSan pass (`TESTS_OK`/`ASAN_TESTS_OK`), `test_ui.py` → `UI_OK` (có flow IR), `py_compile`, `node --check` card, build Docker sạch, nạp + boot + WiFi `192.168.5.87`. Layout cũ `LAY2` (c4.0) bị thay bằng `LAY3` rỗng nên cần tạo lại thiết bị/nút và học lại (đã thống nhất).

**Còn mở**: kiểm chứng giữ 3s nút Đảo chiều trên quạt thật, backup/restore v3 thực tế trên mạch, HA 0.4.1 hiển thị hold.

## 2026-12-29 — Bỏ role, thiết bị RF/IR + nút tự do, hold_ms mọi protocol, backup v3 (c4.0)

**Bối cảnh**: user không muốn role cố định (tạo thiết bị “Đèn” vẫn bị role quạt); chốt bỏ hẳn role, chấp nhận học lại, thiết bị tạo mới chọn RF hoặc IR, nút tên tự do, hold cấu hình từng nút cho mọi protocol, sửa cả backup.

**Đã làm**:
- **Firmware `1.0.0-community-c4.0`**:
  - `device/main/layout.h` mới (`LAY2`): `LayoutDevice {id,name,type=rf|ir}`, `LayoutButton {id,dev,name,kind=empty|raw32|ev1527|pt2262|ir,hold_ms 0..10000,code,unit}`; bỏ hoàn toàn role/fan/switch slot; validate/compact/alloc giữ nguyên; xóa `fan_state.h`, `switch_state.h`.
  - `device/main/rf_state.h` mới: học RF thống nhất tự nhận RAW32 (checksum 5/8/9/10) hoặc fixed 24-bit EV1527/PT2262 (2 khung khớp), rolling `rf_next_code`; capture gọi `observe_rf_raw/observe_rf_fixed`.
  - `ir_state.h` gọn: học frame IR theo button id (không còn `IrSlots`/slot 32); frame lưu NVS key `irb<btn_id>`; `ir_tx.h` thêm `emit_ir_hold`; `tx_test.h` thêm `emit_symbols_hold`/`emit_raw32_hold`/`emit_protocol_hold`.
  - `main.c`: action mới `adddev:<rf|ir>:<name>`, `addbtn:<dev>:<hold_ms>:<name>`, `holdbtn:<id>:<ms>`, `learnbtn:<id>`, `txbtn:<id>`, `namedev:/namebtn:/deldev:/delbtn:/save/cancel`; `hold_ms>0` chạy task `txhold` phát liên tục đủ thời gian cho RAW32/fixed/IR, `/state` báo `tx_hold_btn`+`tx_hold_ms`, chặn action khác, cooldown RF 5s sau khi xong, suspend IR RX khi phát IR; học/lưu/xóa IR theo key `irb<id>`. Lần boot đầu với layout `LAY2` chưa có: tạo layout rỗng, xóa key cũ `profiles/switches/ir_meta/ir0..31` (bạn cho phép học lại); giữ WiFi/mật khẩu NVS.
  - `/state` mới: `{listening, ir_ready, learning, pending, tx_hold_btn, tx_hold_ms, devices:[{id,name,type,buttons:[{id,name,kind,learned,hold_ms}]}], notice, ip, version}`.
  - Backup/restore `SGB3` v3: `BackupHeader + Layout + từng frame IR {btn_id,n,pulses}`; staging `tir0..63` validate hết mới promote sang `irb<id>`; backup cũ v2/raw báo không tương thích (cần học lại).
  - `device/main/index.html`: vẫn sidebar cây/mobile drawer/dark mode; form thêm thiết bị chỉ RF/IR; thêm nút tên + hold ms; hàng nút có badge kind/`Giữ 3s`, nút `Giữ` sửa thời gian, `Học`/`Gửi` theo nút, hiển thị đang phát/đếm ngược, khóa thao tác khi hold.
- **Home Assistant `0.4.0`**: `normalize_devices` chỉ đọc thiết bị RF/IR + nút tự do (`kind`, `learned`, `hold_ms`); bỏ `sensor.py`/4 sensor quạt; `button.py` gửi `txbtn:<id>`, thuộc tính `vietphuong_kind/hold_ms`; `sync_registries` gọn theo id/tên, tự xóa entity/device cũ; card viết lại hiển thị mọi thiết bị RF/IR dạng lưới nút, badge thời gian giữ; `CARD_VERSION`/manifest 0.4.0; README + AGENTS cập nhật.
- **Test**: `device/tests/test.c` viết lại cho layout mới + học RF RAW32/fixed + IR; `test_ui.py` viết lại cho RF/IR/nút tự do/hold/giữ 3s + sidebar/mobile/dark; cài Playwright tạm `/tmp/opencode/pwvenv` với Chrome hệ thống.
- **Phiên bản/trang nạp**: firmware `c4.0`, web manifest `1.0.0-c4.0`, web/index.html `BETA 8`; build Docker C3 sạch (`0xf3270`, 46% trống), cập nhật prebuilt + `SHA256SUMS`.

**Verify**: host gcc/UBSan pass (`TESTS_OK`), `test_ui.py` → `UI_OK` (390/360/768/1240 không tràn ngang), `node --check` JS/API card, `py_compile` HA; build Docker sạch; nạp cả 2 slot OTA qua `/dev/ttyACM1`, hash verified; log boot `App version: 1.0.0-community-c4.0`, `RX=1 part=0 rev=20`, WiFi vào `192.168.5.87`, HTTP `/state` trả 401.

**Còn mở**: user tạo lại thiết bị RF/IR, nút, học lại mã (nhất là nút Đảo chiều đặt hold 3000 ms) và kiểm tra quạt thật; thử backup/restore v3; cập nhật tích hợp HA 0.4.0.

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
