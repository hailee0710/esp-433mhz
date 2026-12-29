"""Local integration for the smart 433 MHz and infrared gateway."""
from datetime import timedelta
import logging
from pathlib import Path
import re

from aiohttp import BasicAuth, ClientError, ClientTimeout
from homeassistant.helpers import device_registry as dr, entity_registry as er
from homeassistant.helpers.aiohttp_client import async_get_clientsession
from homeassistant.helpers.update_coordinator import DataUpdateCoordinator, UpdateFailed

DOMAIN = "vietphuong_fan"
PLATFORMS = ["sensor", "button"]
CARD_VERSION = "0.3.1"
DEVICE_MODELS = {"fan": "Quạt 433 MHz", "switch": "Công tắc 433 MHz", "ir": "Hồng ngoại"}
LEGACY_FAN_LABELS = ["Tắt quạt", "Số 1", "Số 2", "Số 3", "Số 4", "Số 5", "Số 6", "Tắt tất cả", "Đảo đèn"]


async def async_setup(hass, config):
    """Serve only the bundled card, once per HA startup."""
    from homeassistant.components import frontend
    from homeassistant.components.http import StaticPathConfig

    url = "/vietphuong_fan/vietphuong-fan-card.js"
    path = Path(__file__).parent / "frontend" / "vietphuong-fan-card.js"
    try:
        await hass.http.async_register_static_paths(
            [StaticPathConfig(url, str(path), False)]
        )
        frontend.add_extra_js_url(hass, f"{url}?v={CARD_VERSION}")
    except Exception:
        logging.getLogger(__name__).exception(
            "Cannot register the dashboard card. Entities remain available"
        )
    return True


class Gateway:
    """Authenticated access to the ESP web API."""

    def __init__(self, hass, host, password):
        self.session = async_get_clientsession(hass)
        self.base = f"http://{host}"
        self.auth = BasicAuth("admin", password)
        self.timeout = ClientTimeout(total=5)

    async def state(self):
        async with self.session.get(
            f"{self.base}/state", auth=self.auth, timeout=self.timeout, allow_redirects=False
        ) as response:
            response.raise_for_status()
            state = await response.json()
            if not isinstance(state, dict) or not {"fan1_speed", "fan2_speed", "listening"} <= state.keys():
                raise ValueError("Unexpected gateway state")
            return state

    async def send(self, command):
        async with self.session.post(
            f"{self.base}/action", auth=self.auth, timeout=self.timeout,
            headers={"X-Fan": "1"}, data=command, allow_redirects=False
        ) as response:
            message = await response.text()
            if response.status != 200:
                raise ValueError(message)


def _learned(state, dtype, slot):
    if dtype == "fan":
        mask = state.get("mask", 0) or 0
    elif dtype == "switch":
        mask = state.get("sw_mask", 0) or 0
    else:
        mask = state.get("ir_mask", 0) or 0
    try:
        return bool((int(mask) >> int(slot)) & 1)
    except (TypeError, ValueError):
        return False


def normalize_devices(state):
    """Return a stable list of devices and buttons from gateway state."""
    state = state or {}
    raw = state.get("devices")
    if isinstance(raw, list):
        devices = []
        for item in raw:
            if not isinstance(item, dict) or "id" not in item:
                continue
            dtype = item.get("type")
            if dtype not in DEVICE_MODELS:
                continue
            try:
                dev_id = int(item["id"])
            except (TypeError, ValueError):
                continue
            buttons = []
            for button in item.get("buttons") or []:
                if not isinstance(button, dict) or "id" not in button:
                    continue
                try:
                    btn_id = int(button["id"])
                    slot = int(button["slot"])
                except (KeyError, TypeError, ValueError):
                    continue
                entry = {
                    "id": btn_id,
                    "name": str(button.get("name") or f"Nút {slot + 1}"),
                    "slot": slot,
                    "learned": _learned(state, dtype, slot),
                }
                if dtype == "fan":
                    try:
                        role = int(button["role"])
                    except (KeyError, TypeError, ValueError):
                        role = slot % 9
                    entry["role"] = role
                buttons.append(entry)
            devices.append({
                "id": dev_id,
                "name": str(item.get("name") or f"Thiết bị {dev_id}"),
                "type": dtype,
                "fan": int(item.get("fan", 0) or 0) if dtype == "fan" else 0,
                "buttons": buttons,
            })
        return devices

    # Fallback for older firmware without a device layout.
    devices = []
    names = state.get("names") if isinstance(state.get("names"), list) else []
    mask = int(state.get("mask", 0) or 0)
    for fan in range(2):
        name = str(names[fan]) if fan < len(names) and names[fan] else f"Quạt {fan + 1}"
        buttons = []
        for role, label in enumerate(LEGACY_FAN_LABELS):
            slot = fan * 9 + role
            buttons.append({
                "id": 1000 + slot, "name": label, "slot": slot, "role": role,
                "learned": bool((mask >> slot) & 1),
            })
        devices.append({
            "id": 100 + fan, "name": name, "type": "fan", "fan": fan,
            "buttons": buttons, "_legacy": True,
        })
    ir_names = state.get("ir_names") if isinstance(state.get("ir_names"), list) else []
    ir_mask = int(state.get("ir_mask", 0) or 0)
    ir_buttons = []
    for slot in range(32):
        if not (ir_mask >> slot) & 1:
            continue
        name = str(ir_names[slot]) if slot < len(ir_names) and ir_names[slot] else f"Lệnh {slot + 1}"
        ir_buttons.append({"id": 2000 + slot, "name": name, "slot": slot, "learned": True})
    if ir_buttons:
        devices.append({
            "id": 102, "name": "Điều khiển hồng ngoại", "type": "ir",
            "fan": 0, "buttons": ir_buttons, "_legacy": True,
        })
    return devices


def get_layout(coordinator):
    """Normalize and index the layout once per coordinator data snapshot."""
    data = coordinator.data
    cached = getattr(coordinator, "_vp_layout_cache", None)
    if cached is not None and cached[0] is data:
        return cached[1]
    devices = normalize_devices(data)
    device_index = {}
    button_index = {}
    for device in devices:
        base = (bool(device.get("_legacy")), device["id"])
        device_index[base] = device
        for button in device["buttons"]:
            button_index[base + (button["id"],)] = (device, button)
    snapshot = (devices, device_index, button_index)
    coordinator._vp_layout_cache = (data, snapshot)
    return snapshot


def _device_key(dev):
    return f"legacy_{dev['id']}" if dev.get("_legacy") else f"dev_{dev['id']}"


def device_identifier(entry, dev):
    if dev.get("_legacy"):
        if dev["type"] == "fan":
            return f"{entry.entry_id}_{dev.get('fan', 0) + 1}"
        if dev["type"] == "ir":
            return f"{entry.entry_id}_ir"
    return f"{entry.entry_id}_{_device_key(dev)}"


def button_unique_id(entry, dev, button):
    if dev.get("_legacy"):
        if dev["type"] == "fan":
            return f"{entry.entry_id}_tx_{button['slot']}"
        if dev["type"] == "ir":
            return f"{entry.entry_id}_txir_{button['slot']}"
    return f"{entry.entry_id}_{_device_key(dev)}_btn_{button['id']}"


def sensor_unique_id(entry, dev, field):
    if dev.get("_legacy") and dev["type"] == "fan":
        return f"{entry.entry_id}_{dev.get('fan', 0) + 1}_{field}"
    return f"{entry.entry_id}_{_device_key(dev)}_{field}"


def device_info(entry, dev):
    return {
        "identifiers": {(DOMAIN, device_identifier(entry, dev))},
        "name": dev["name"],
        "manufacturer": "ESP32",
        "model": DEVICE_MODELS.get(dev["type"], "Thiết bị"),
        "configuration_url": f"http://{entry.data['host']}",
    }


def layout_signature(devices):
    return repr([
        (
            bool(dev.get("_legacy")), dev["id"], dev["name"], dev["type"], dev.get("fan", 0),
            [(b["id"], b["name"], b["slot"], b.get("role")) for b in dev["buttons"]],
        )
        for dev in devices
    ])


def _suffix(entry, unique_id):
    prefix = f"{entry.entry_id}_"
    if isinstance(unique_id, str) and unique_id.startswith(prefix):
        return unique_id[len(prefix):]
    return None


def _target_maps(devices):
    fan_devs = {}
    fan_buttons = {}
    ir_buttons = {}
    switch_buttons = {}
    for dev in devices:
        if dev["type"] == "fan":
            fan_devs[dev.get("fan", 0)] = dev
        for button in dev["buttons"]:
            if dev["type"] == "fan":
                fan_buttons[button["slot"]] = (dev, button)
            elif dev["type"] == "ir":
                ir_buttons[button["slot"]] = (dev, button)
            elif dev["type"] == "switch":
                switch_buttons[button["slot"]] = (dev, button)
    return fan_devs, fan_buttons, ir_buttons, switch_buttons


def _choose_ir_target(entry, existing_entities, devices):
    ir_devs = [dev for dev in devices if dev["type"] == "ir"]
    if not ir_devs:
        return None
    if len(ir_devs) == 1:
        return ir_devs[0]
    slot_to_dev = {button["slot"]: dev for dev in ir_devs for button in dev["buttons"]}
    votes = {}
    for entity in existing_entities:
        if entity.platform != DOMAIN:
            continue
        suffix = _suffix(entry, entity.unique_id) or ""
        slot = None
        if suffix.startswith("txir_"):
            try:
                slot = int(suffix[5:])
            except ValueError:
                slot = None
        else:
            match = re.fullmatch(r"legacy_102_btn_(\d+)", suffix)
            if match:
                slot = int(match.group(1)) - 2000
        if slot is not None and slot in slot_to_dev:
            dev = slot_to_dev[slot]
            key = (bool(dev.get("_legacy")), dev["id"])
            votes[key] = votes.get(key, 0) + 1
    if votes:
        best = max(votes, key=votes.get)
        for dev in ir_devs:
            if (bool(dev.get("_legacy")), dev["id"]) == best:
                return dev
    return ir_devs[0]


def _entity_target(entry, entity, fan_devs, fan_buttons, ir_buttons, switch_buttons):
    suffix = _suffix(entry, entity.unique_id)
    if suffix is None:
        return None
    domain = entity.entity_id.split(".", 1)[0]
    if domain == "sensor":
        if suffix in ("1_speed", "1_light", "2_speed", "2_light"):
            dev = fan_devs.get(int(suffix[0]) - 1)
            field = suffix.split("_", 1)[1]
            return (dev, sensor_unique_id(entry, dev, field)) if dev else None
        match = re.fullmatch(r"legacy_10([01])_(speed|light)", suffix)
        if match:
            dev = fan_devs.get(int(match.group(1)))
            return (dev, sensor_unique_id(entry, dev, match.group(2))) if dev else None
        return None
    if domain == "button":
        if suffix.startswith("tx_"):
            try:
                item = fan_buttons.get(int(suffix[3:]))
            except ValueError:
                item = None
            return (item[0], button_unique_id(entry, item[0], item[1])) if item else None
        if suffix.startswith("txir_"):
            try:
                item = ir_buttons.get(int(suffix[5:]))
            except ValueError:
                item = None
            return (item[0], button_unique_id(entry, item[0], item[1])) if item else None
        if suffix.startswith("txsw_"):
            try:
                item = switch_buttons.get(int(suffix[5:]))
            except ValueError:
                item = None
            return (item[0], button_unique_id(entry, item[0], item[1])) if item else None
        match = re.fullmatch(r"legacy_(10[012])_btn_(\d+)", suffix)
        if match:
            legacy_dev = int(match.group(1))
            button_id = int(match.group(2))
            if legacy_dev in (100, 101):
                slot = button_id - 1000
                item = fan_buttons.get(slot)
            elif legacy_dev == 102:
                slot = button_id - 2000
                item = ir_buttons.get(slot)
            else:
                item = None
            return (item[0], button_unique_id(entry, item[0], item[1])) if item else None
    return None


def sync_registries(hass, entry, devices):
    """Move old registry entries to the new layout while preserving IDs."""
    registry = er.async_get(hass)
    device_registry = dr.async_get(hass)
    existing_entities = list(er.async_entries_for_config_entry(registry, entry.entry_id))
    existing_devices = list(dr.async_entries_for_config_entry(device_registry, entry.entry_id))
    fan_devs, fan_buttons, ir_buttons, switch_buttons = _target_maps(devices)
    ir_target = _choose_ir_target(entry, existing_entities, devices)
    desired_ident_to_dev = {
        (DOMAIN, device_identifier(entry, dev)): dev for dev in devices
    }

    ident_owner = {}
    for device in existing_devices:
        for ident in device.identifiers:
            ident_owner[ident] = device
    for device in existing_devices:
        target = None
        for domain_name, ident in device.identifiers:
            if domain_name != DOMAIN:
                continue
            if (domain_name, ident) in desired_ident_to_dev:
                target = desired_ident_to_dev[(domain_name, ident)]
                break
            suffix = _suffix(entry, ident)
            if suffix in ("1", "2"):
                target = fan_devs.get(int(suffix) - 1)
            elif suffix == "ir":
                target = ir_target
            elif suffix == "legacy_100":
                target = fan_devs.get(0)
            elif suffix == "legacy_101":
                target = fan_devs.get(1)
            elif suffix == "legacy_102":
                target = ir_target
            if target:
                break
        if not target:
            continue
        new_ident = (DOMAIN, device_identifier(entry, target))
        if new_ident in device.identifiers:
            continue
        holder = ident_owner.get(new_ident)
        if holder is not None and holder.id != device.id:
            continue
        old_identifiers = list(device.identifiers)
        device_registry.async_update_device(device.id, new_identifiers={new_ident})
        for old_ident in old_identifiers:
            if ident_owner.get(old_ident) is device:
                del ident_owner[old_ident]
        ident_owner[new_ident] = device

    for dev in devices:
        ident = (DOMAIN, device_identifier(entry, dev))
        model = DEVICE_MODELS.get(dev["type"], "Thiết bị")
        device = device_registry.async_get_or_create(
            config_entry_id=entry.entry_id,
            identifiers={ident},
            name=dev["name"],
            manufacturer="ESP32",
            model=model,
            configuration_url=f"http://{entry.data['host']}",
        )
        if device.name != dev["name"] or device.model != model or device.manufacturer != "ESP32":
            device_registry.async_update_device(
                device.id, name=dev["name"], manufacturer="ESP32", model=model
            )

    ident_to_id = {}
    for device in dr.async_entries_for_config_entry(device_registry, entry.entry_id):
        for ident in device.identifiers:
            if ident in desired_ident_to_dev:
                ident_to_id[ident] = device.id

    for entity in existing_entities:
        if entity.platform != DOMAIN:
            continue
        domain = entity.entity_id.split(".", 1)[0]
        target = _entity_target(entry, entity, fan_devs, fan_buttons, ir_buttons, switch_buttons)
        if not target:
            continue
        target_dev, target_uid = target
        target_device_id = ident_to_id.get((DOMAIN, device_identifier(entry, target_dev)))
        if entity.unique_id == target_uid and (
            not target_device_id or entity.device_id == target_device_id
        ):
            continue
        collision = registry.async_get_entity_id(domain, DOMAIN, target_uid)
        if collision and collision != entity.entity_id:
            continue
        changes = {}
        if entity.unique_id != target_uid:
            changes["new_unique_id"] = target_uid
        if target_device_id and entity.device_id != target_device_id:
            changes["device_id"] = target_device_id
        if changes:
            registry.async_update_entity(entity.entity_id, **changes)

    button_ids = {button_unique_id(entry, dev, b) for dev in devices for b in dev["buttons"]}
    sensor_ids = {
        sensor_unique_id(entry, dev, field)
        for dev in devices if dev["type"] == "fan" for field in ("speed", "light")
    }
    desired_unique_ids = button_ids | sensor_ids
    for entity in er.async_entries_for_config_entry(registry, entry.entry_id):
        if entity.platform != DOMAIN:
            continue
        if entity.unique_id not in desired_unique_ids:
            registry.async_remove(entity.entity_id)
            if entity.entity_id in hass.states.async_entity_ids():
                hass.states.async_remove(entity.entity_id)

    desired_identifiers = set(desired_ident_to_dev)
    for device in dr.async_entries_for_config_entry(device_registry, entry.entry_id):
        if any(ident[0] == DOMAIN for ident in device.identifiers) and not (
            device.identifiers & desired_identifiers
        ):
            device_registry.async_remove_device(device.id)


async def async_setup_entry(hass, entry):
    gateway = Gateway(hass, entry.data["host"], entry.data["password"])

    async def update():
        try:
            return await gateway.state()
        except (ClientError, TimeoutError, ValueError) as error:
            raise UpdateFailed("Gateway unavailable") from error

    coordinator = DataUpdateCoordinator(
        hass, logging.getLogger(__name__), name=DOMAIN,
        config_entry=entry, update_method=update, update_interval=timedelta(seconds=2),
    )
    await coordinator.async_config_entry_first_refresh()
    devices = get_layout(coordinator)[0]
    signature = layout_signature(devices)
    hass.data.setdefault(DOMAIN, {})[entry.entry_id] = {
        "gateway": gateway, "coordinator": coordinator,
        "signature": signature, "reloading": False,
    }
    sync_registries(hass, entry, devices)
    await hass.config_entries.async_forward_entry_setups(entry, PLATFORMS)

    def on_update():
        data = hass.data.get(DOMAIN, {}).get(entry.entry_id)
        if not data or not coordinator.last_update_success:
            return
        new_signature = layout_signature(get_layout(coordinator)[0])
        if new_signature != data["signature"]:
            data["signature"] = new_signature
            if not data.get("reloading"):
                data["reloading"] = True
                hass.config_entries.async_schedule_reload(entry.entry_id)

    entry.async_on_unload(coordinator.async_add_listener(on_update))
    return True


async def async_unload_entry(hass, entry):
    unloaded = await hass.config_entries.async_unload_platforms(entry, PLATFORMS)
    if unloaded:
        hass.data.get(DOMAIN, {}).pop(entry.entry_id, None)
    return unloaded
