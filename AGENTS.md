# AGENTS.md — esp-433mhz (Bộ điều khiển thông minh)

Repo gồm firmware ESP32 + CC1101 433 MHz gateway, trang nạp web và tích hợp Home Assistant (`vietphuong_fan`, phát hành qua HACS). Nhánh `port/esp32c3` chạy trên ESP32-C3 SuperMini (4 MB flash, không PSRAM); nhánh `community/1.0` là bản ESP32-S3 N16R8. Firmware dùng ESP-IDF 5.5.

## Layout

- `device/` — firmware ESP-IDF
  - `main/main.c` — Wi-Fi provisioning, HTTP server, NVS, nạp cấu hình quạt/công tắc; action layout thiết bị/nút động
  - `main/layout.h` — mô hình `Devices`/`Buttons` lưu NVS (`layout`), action `adddev:/namedev:/deldev:/addbtn(fan):/namebtn:/delbtn:`, `/state` có thêm mảng `devices`
  - `main/capture.h` — ISR GDO2, hàng đợi edge, tách frame, ring buffer
  - `main/decode.h` — nhận dạng RAW32 / PT2262 / EV1527 / RC_Switch
  - `main/fan_state.h` — `Profiles` của quạt, học quạt, mã hóa lệnh quạt
  - `main/switch_state.h` — học công tắc 433 MHz dùng mã cố định (EV1527/PT2262)
  - `main/ir_state.h` — học/lưu 32 lệnh IR thô (NVS `fan_cfg`), rút gọn khung lặp
  - `main/ir_capture.h` — ISR GPIO2, hàng đợi cạnh, ghép khung IR
  - `main/ir_tx.h` — phát lại IR bằng RMT + sóng mang 38 kHz
  - `main/tx_test.h` — phát OOK bằng RMT, gửi lệnh quạt/công tắc
  - `main/ota_web.h` — OTA qua HTTP, kiểm tra chip_id
  - `main/index.html` — UI nhúng vào firmware
  - `tests/test.c` — test logic chạy trên host, không cần phần cứng
- `web/` — trang nạp USB/OTA cho C3 (`index.html`, `manifest.json`, `firmware/` prebuilt + `SHA256SUMS`)
- `custom_components/vietphuong_fan/` — tích hợp Home Assistant
  - `__init__.py` — `Gateway` HTTP client, `DataUpdateCoordinator` (2 s poll), static card registration, `device_info()` and `device_info_ir()`
  - `sensor.py` — 4 sensors per gateway: fan 1/2 × `speed`/`light`
  - `button.py` — 9 command buttons per fan plus dynamic IR buttons (one device "Điều khiển hồng ngoại", added/updated from `ir_mask`; IR buttons have no `vietphuong_command`/`vietphuong_gateway` attributes)
  - `config_flow.py` — IPv4 + web password, unique_id = host
  - `frontend/vietphuong-fan-card.js` — bundled Lit-free custom card (plain JS, no build)
  - `strings.json` + `translations/{en,vi}.json`; `brand/` icons
- `firmware/Alpha2.10/Fan-S3-N16R8-Alpha2.10-USB.zip` — archived USB installer for new S3 boards (do not modify casually)
- `hacs.json`, `dashboard-card.yaml`, `README.md` (Vietnamese user docs)

## Gateway protocol

- Base `http://<ip>`, HTTP only, BasicAuth `admin:<password>`, 5 s timeout, `allow_redirects=False`
- `GET /state` → JSON with `fan1_speed`, `fan2_speed`, `listening`, plus `fan{N}_light`, `fan{N}_source` (`tx_unconfirmed` when RF sent but not confirmed), `fan{N}_requested_speed`, `mask`, `learning`, `pending`, `sw_mask`, `sw_count`, `sw_learning`, `sw_pending`, `ir_mask`, `ir_count`, `ir_learning`, `ir_pending`, `ir_ready`, `ir_names` (32 strings), `notice`, `ip`, `version`. `-1` means unknown.
- `POST /action` with header `X-Fan: 1`; non-200 raises `ValueError` with response text.
- Fan commands: fan 1 = 0–8, fan 2 = 9–17. Off = `N`, speeds 1–6 = `N+1..N+6`, off-all = `N+7`, toggle light = `N+8`.
- Fan actions: `learn_<n>`, `tx_<n>`, `save`, `cancel`, `clear_<f>`, `name<f>:<text>`.
- Switch actions: `learnsw_<n>` (0..7), `txsw_<n>`, `savesw`, `cleansw_<n>`; `cancel` hủy cả ba loại.
- IR actions: `learnir_<n>` (0..31, requires `ir_ready`), `txir_<n>` (also sends pending frame for testing; works for saved slots even when `ir_ready` is false), `saveir`, `clearir_<n>`, `nameir<n>:<text>` (used slot only, max 32 UTF-8 bytes, printable, no `"` or `\`). `cancel` cancels IR learning too. IR and 433 MHz TX never run simultaneously; IR RX interrupt is disabled during IR TX. One command stores gaps up to <200 ms and total airtime ≤2 s (bounds the global lock).
- Sensor values are inferred from RF reception, not guaranteed actual fan state. Light button toggles.

## Version bump checklist

- Firmware: `device/main/board.h` (`VERSION`) and `device/CMakeLists.txt` (`PROJECT_VER`).
- Web flasher: `web/manifest.json` version, `web/index.html` header, `README.md` title.
- HA integration: `custom_components/vietphuong_fan/manifest.json` (source of truth), README title, and the card cache-buster `frontend.add_extra_js_url(hass, f"{url}?v=...")` in `__init__.py`.
- After changing firmware, rebuild prebuilt files in `web/firmware/` and regenerate `SHA256SUMS`.

## Build and test

- C3 build: `cd device && idf.py set-target esp32c3 && idf.py build` (ESP-IDF 5.5). On this NTFS repo (`/mnt/Hai`) mbedtls symlinks fail; copy `device/` to `/tmp` (ext4) and build with Docker `espressif/idf:v5.5` (`--user $(id -u):$(id -g) -e HOME=/tmp`), then copy binaries back to `web/firmware/`.
- Logic tests: `gcc -std=gnu11 -Wall -Wextra -Werror -fsanitize=undefined -I device/main device/tests/test.c -o /tmp/check && /tmp/check`.
- Prebuilt USB image: `esptool merge_bin -o web/firmware/community-usb.bin @device/build/flash_args`; OTA image is `device/build/vp_fan_community.bin` copied to `web/firmware/community-ota.bin`; then `sha256sum` into `SHA256SUMS`.

## Conventions and gotchas

- Keep display strings and user docs in Vietnamese; add translation keys to both `en.json` and `vi.json` (and `strings.json`).
- Card reads entities by custom attributes (`vietphuong_gateway`, `vietphuong_fan`, `vietphuong_field`, `vietphuong_command`) — renaming these breaks the card.
- Card JS is served from `frontend/` via Home Assistant static path; no bundling, edit directly.
- OTA validates `chip_id`; never flash an S3 image to C3 or vice versa.
- Firmware ZIP contains `merged.bin` at 0x0: only for new ESP32-S3 N16R8 boards, wipes NVS/Wi-Fi config, never for OTA.
- Switch learning supports fixed 24-bit EV1527/PT2262 only; rolling-code remotes cannot be replayed.
- IR hardware: GPIO1 = SND (LED driver, 38 kHz carrier via RMT), GPIO2 = REC (demodulated receiver, GPIO edge capture, auto polarity); module VCC = 3V3 per seller. GPIO2 is an ESP32-C3 strapping pin: REC must idle HIGH at reset or the chip enters download boot; if the receiver idles LOW, move REC to GPIO0 and set `IR_RX=0` in `board.h`. `IR_TX_ACTIVE_LOW` in `board.h` flips LED polarity (sets RMT `invert_out`). Up to 1024 pulses per IR slot with `uint32_t` durations (NVS blobs `ir0`..`ir31` + `ir_meta`); `.vpf` backup contains only fan codes, not IR. `ir_ready` reports whether IR capture started; TX does not depend on it.
- No secrets or credentials are stored in the repo.
