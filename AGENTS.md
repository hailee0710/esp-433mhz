# AGENTS.md — esp-433mhz (Quạt thông minh Việt Phương)

Home Assistant custom integration (`vietphuong_fan`) for an ESP32-S3 + CC1101 433 MHz fan gateway, published as a HACS repo. No build system, tests, linter, or CI — verification is manual in a real Home Assistant instance. The ESP32 firmware is **not** in this repo; only an archived binary installer ZIP exists under `firmware/`.

## Layout

- `custom_components/vietphuong_fan/` — the integration (single HACS component)
  - `__init__.py` — `Gateway` HTTP client, `DataUpdateCoordinator` (2 s poll), static card registration, `device_info()`
  - `sensor.py` — 4 sensors per gateway: fan 1/2 × `speed`/`light`
  - `button.py` — 9 command buttons per fan (press sends RF command)
  - `config_flow.py` — IPv4 + web password, unique_id = host
  - `frontend/vietphuong-fan-card.js` — bundled Lit-free custom card (no build step; plain JS)
  - `strings.json` + `translations/{en,vi}.json` — UI strings (Vietnamese UI is primary)
  - `brand/` — icons/logos
- `firmware/Alpha2.10/Fan-S3-N16R8-Alpha2.10-USB.zip` — archived USB installer for new boards (do not modify casually)
- `hacs.json`, `dashboard-card.yaml`, `README.md` (Vietnamese user docs)

## ESP gateway protocol (inferred from code; firmware source absent)

- Base `http://<ip>`, HTTP only, BasicAuth `admin:<password>`, 5 s timeout, `allow_redirects=False`
- `GET /state` → must contain `fan1_speed`, `fan2_speed`, `listening`; sensors also read `fan{N}_light`, `fan{N}_source` (`tx_unconfirmed` when RF command sent but not confirmed by sensor), `fan{N}_requested_speed`. `-1` means unknown.
- `POST /action` with header `X-Fan: 1` and body `tx_<n>`; non-200 raises `ValueError` with response text.
- Command map: fan 1 = 0–8, fan 2 = 9–17. Off = `N`, speeds 1–6 = `N+1..N+6`, off-all = `N+7`, toggle light = `N+8`.
- Sensor values are inferred from RF reception, not guaranteed actual fan state. Light button toggles.

## Version bump checklist

Version lives in `manifest.json` (source of truth), `README.md` title, and the card cache-buster `frontend.add_extra_js_url(hass, f"{url}?v=...")` in `__init__.py`. The cache-buster is currently out of sync (`0.2.11` while manifest is `0.2.12`) — update it when touching the card or releasing. `dashboard-card.yaml` / README card YAML use card type `custom:vietphuong-fan-card`.

## Conventions and gotchas

- Keep sensor/entity display strings and user docs in Vietnamese; add translation keys to both `en.json` and `vi.json` (and `strings.json`).
- Card reads entities by custom attributes (`vietphuong_gateway`, `vietphuong_fan`, `vietphuong_field`, `vietphuong_command`) — renaming these breaks the card. Optional card config `host` filters to one gateway when multiple ESPs exist.
- Card JS is served from `frontend/` via Home Assistant static path; there is no npm/tsconfig and no bundling — edit the file directly.
- Firmware ZIP contains `merged.bin` written at 0x0: only for new ESP32-S3 N16R8 boards, wipes NVS/Wi-Fi config, never use for OTA. README pins its SHA-256; verify if replacing it.
- Integration deploys by copying `custom_components/vietphuong_fan/` into HA `/config/custom_components/` and restarting HA. `manifest.json` version must match the release.
- No secrets or credentials are stored in the repo.
