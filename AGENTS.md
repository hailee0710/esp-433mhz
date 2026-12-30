# AGENTS.md — esp-433mhz (Bộ điều khiển thông minh)

Repo gồm firmware ESP32 + CC1101 433 MHz gateway, trang nạp web và tích hợp Home Assistant (`smart_controller`, phát hành qua HACS). Nhánh `port/esp32c3` chạy trên ESP32-C3 SuperMini (4 MB flash, không PSRAM); nhánh `community/1.0` là bản ESP32-S3 N16R8. Firmware dùng ESP-IDF 5.5.

## Layout

- `device/` — firmware ESP-IDF
  - `main/main.c` — Wi-Fi provisioning, HTTP server, NVS, action thiết bị/nút, học lưu RF/IR, phát thường/hold theo nút, backup/restore v3
  - `main/layout.h` — mô hình `Layout` (`LAY3`) lưu NVS (`layout`): thiết bị chỉ `rf`/`ir`, nút tự do `id/dev/name/kind/hold_ms/code/unit`, `ir_gen` cho thế hệ key IR; action `adddev:/namedev:/deldev:/addbtn:<dev>:<hold_ms>:<name>/namebtn:/holdbtn:/delbtn:/learnbtn:/txbtn:/save/cancel`
  - `main/capture.h` — ISR GDO2, hàng đợi edge, tách frame, ring buffer
  - `main/decode.h` — nhận dạng RAW32 / PT2262 / EV1527 / RC_Switch
  - `main/rf_state.h` — học RF tự nhận RAW32 hoặc fixed EV1527/PT2262, mã rolling `rf_next_code`
  - `main/ir_state.h` — học frame IR thô, rút gọn khung lặp (không còn slot/name cố định)
  - `main/ir_capture.h` — ISR GPIO2, hàng đợi cạnh, ghép khung IR
  - `main/ir_tx.h` — phát lại IR bằng RMT + sóng mang 38 kHz, hỗ trợ hold lặp frame
  - `main/tx_test.h` — phát OOK RAW32/fixed 433 bằng RMT, hỗ trợ hold phát liên tục
  - `main/ota_web.h` — OTA qua HTTP, kiểm tra chip_id
  - `main/index.html` — UI nhúng vào firmware (sidebar cây, mobile drawer, dark mode)
  - `tests/test.c` — test logic chạy trên host, không cần phần cứng
- `web/` — trang nạp USB/OTA cho C3 (`index.html`, `manifest.json`, `firmware/` prebuilt + `SHA256SUMS`)
- `custom_components/smart_controller/` — tích hợp Home Assistant
  - `__init__.py` — `Gateway` HTTP client, `DataUpdateCoordinator` (2 s poll), static card registration, `normalize_devices`, `sync_registries`
  - `button.py` — dynamic command buttons from `/state.devices` (gửi `txbtn:<id>`, thuộc tính `smart_controller_kind`, `smart_controller_hold_ms`)
  - `switch.py` — entity `switch.*` đại diện mỗi nút (stateless, turn_on/off đều gửi `txbtn:<id>`) để Google Home hiển thị dạng công tắc/thiết bị
  - `config_flow.py` — IPv4 + username + web password, unique_id = host
  - `frontend/smart-controller-card.js` — bundled Lit-free custom card (plain JS, no build), hiển thị mọi thiết bị RF/IR
  - `strings.json` + `translations/{en,vi}.json`; `brand/` icons
- `firmware/Alpha2.10/Fan-S3-N16R8-Alpha2.10-USB.zip` — archived USB installer for new S3 boards (do not modify casually)
- `hacs.json`, `dashboard-card.yaml`, `README.md` (Vietnamese user docs)

## Gateway protocol

- Base `http://<ip>`, HTTP only, BasicAuth `<username>:<password>` (username mặc định `admin`, đổi được qua action `user:<name>` lưu NVS key `user`), 5 s timeout, `allow_redirects=False`
- `GET /state` → JSON `{listening, ir_ready, learning, pending, tx_hold_btn, tx_hold_ms, user, devices:[{id,name,type:"rf"|"ir",buttons:[{id,name,kind:"none"|"raw32"|"ev1527"|"pt2262"|"ir",learned,hold_ms}]}], notice, ip, wifi, version}`. `learning`/`pending` là button id (hoặc -1); `tx_hold_btn`/`tx_hold_ms` báo lệnh đang phát hold và thời gian còn lại; `wifi` là SSID STA đã cấu hình.
- `POST /action` with header `X-Fan: 1`; non-200 raises `ValueError` with response text. Mọi action bị từ chối khi `tx_hold_active`/restoring/backing_up.
- Actions: `user:<name>`, `password:<10..63 ký tự ASCII in được>`, `adddev:<rf|ir>:<name>`, `namedev:<id>:<name>`, `deldev:<id>`, `addbtn:<dev>:<hold_ms>:<name>` (hold_ms 0..10000), `namebtn:<id>:<name>`, `holdbtn:<id>:<ms>`, `delbtn:<id>`, `learnbtn:<id>`, `txbtn:<id>`, `save`, `cancel`, `wifi\n<ssid>\n<pass>`.
- Thiết bị RF học tự nhận RAW32 (checksum 5/8/9/10, rolling `rf_next_code`) hoặc fixed 24-bit EV1527/PT2262; thiết bị IR học frame thô. Mỗi nút lưu riêng `kind/code/unit/hold_ms`; frame IR lưu NVS key `ir<gen>_<button_id>`.
- Hold: `hold_ms>0` chạy task riêng phát liên tục đủ thời gian cho cả RAW32/fixed/IR, không chặn HTTP; cooldown RF 5 s tính từ lúc kết thúc; IR RX bị suspend trong lúc phát.
- Backup mới magic `SGB3` version 3: `BackupHeader` + `Layout` + từng frame IR `{btn_id,n,pulses}`; kích thước tối đa `BACKUP_MAX_SIZE` (64 frame × 1024 xung) dùng chung cho backup/restore. Frame IR lưu key `ir<gen>_<btn_id>` theo `Layout.ir_gen`; restore ghi thế hệ mới, chỉ swap blob `layout` sau khi toàn bộ frame hợp lệ, lỗi thì xóa thế hệ mới và giữ nguyên layout cũ; backup cũ v2/raw không tương thích.
- `tx_seq.h`: rolling counter RAW32 lưu theo button id (không theo index mảng), prune khi compact/xóa, reset khi học lại, clear khi restore. `ir_store.h`: lưu IR + layout trong một giao dịch NVS, rollback frame/layout cũ khi bất kỳ bước ghi/commit lỗi.
- Restore và OTA bị từ chối khi đang hold (`tx_hold_active`) hoặc bận restore/backup/OTA; mọi action bị từ chối khi `ota_busy`. HA trả `smart_controller_holding`/`smart_controller_hold_remaining_ms`, card khóa nút và hiển thị đếm ngược khi hold.
- Trang web ESP (`device/main/index.html`): sidebar trái dạng cây (Thiết bị → thiết bị/nút; Cài đặt), drawer mobile ≤900px, dark mode lưu `localStorage` key `vp-fan-theme`; thêm thiết bị chỉ chọn RF/IR, nút tên tự do + hold ms, badge kind/giữ 3s.

## Version bump checklist

- Firmware: `device/main/board.h` (`VERSION`) and `device/CMakeLists.txt` (`PROJECT_VER`).
- Web flasher: `web/manifest.json` version, `web/index.html` header, `README.md` title.
- HA integration: `custom_components/smart_controller/manifest.json` (source of truth), README title, and the card cache-buster `frontend.add_extra_js_url(hass, f"{url}?v=...")` in `__init__.py`.
- After changing firmware, rebuild prebuilt files in `web/firmware/` and regenerate `SHA256SUMS`.

## Build and test

- C3 build: `cd device && idf.py set-target esp32c3 && idf.py build` (ESP-IDF 5.5). On this NTFS repo (`/mnt/Hai`) mbedtls symlinks fail; copy `device/` to `/tmp` (ext4) and build with Docker `espressif/idf:v5.5` (`--user $(id -u):$(id -g) -e HOME=/tmp`), then copy binaries back to `web/firmware/`.
- Logic tests: `gcc -std=gnu11 -Wall -Wextra -Werror -fsanitize=undefined -I device/main device/tests/test.c -o /tmp/check && /tmp/check`.
- Prebuilt USB image: `esptool merge_bin -o web/firmware/community-usb.bin @device/build/flash_args`; OTA image is `device/build/vp_fan_community.bin` copied to `web/firmware/community-ota.bin`; then `sha256sum` into `SHA256SUMS`.

## Conventions and gotchas

- Keep display strings and user docs in Vietnamese; add translation keys to both `en.json` and `vi.json` (and `strings.json`).
- Card reads entities by custom attributes (`smart_controller_gateway`, `smart_controller_device_id`, `smart_controller_button_id`, `smart_controller_button_name`, `smart_controller_device_name`, `smart_controller_device_type`, `smart_controller_kind`, `smart_controller_learned`, `smart_controller_hold_ms`, `smart_controller_holding`, `smart_controller_hold_remaining_ms`) — renaming these breaks the card.
- Card JS is served from `frontend/` via Home Assistant static path; no bundling, edit directly.
- OTA validates `chip_id`; never flash an S3 image to C3 or vice versa.
- Firmware ZIP contains `merged.bin` at 0x0: only for new ESP32-S3 N16R8 boards, wipes NVS/Wi-Fi config, never for OTA.
- Switch learning supports fixed 24-bit EV1527/PT2262 only; rolling-code remotes cannot be replayed.
- IR hardware: GPIO1 = SND (LED driver, 38 kHz carrier via RMT), GPIO2 = REC (demodulated receiver, GPIO edge capture, auto polarity); module VCC = 3V3 per seller. GPIO2 is an ESP32-C3 strapping pin: REC must idle HIGH at reset or the chip enters download boot; if the receiver idles LOW, move REC to GPIO0 and set `IR_RX=0` in `board.h`. `IR_TX_ACTIVE_LOW` in `board.h` flips LED polarity (sets RMT `invert_out`). Up to 1024 pulses per IR slot with `uint32_t` durations (NVS blobs `ir0`..`ir31` + `ir_meta`); `.vpf` backup contains only fan codes, not IR. `ir_ready` reports whether IR capture started; TX does not depend on it.
- No secrets or credentials are stored in the repo.
