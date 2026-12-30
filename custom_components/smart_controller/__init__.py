"""Local integration for the generic RF/IR smart controller."""
from datetime import timedelta
import logging
from pathlib import Path

from aiohttp import BasicAuth, ClientError, ClientTimeout
from homeassistant.helpers import device_registry as dr, entity_registry as er
from homeassistant.helpers.aiohttp_client import async_get_clientsession
from homeassistant.helpers.update_coordinator import DataUpdateCoordinator, UpdateFailed

DOMAIN = "smart_controller"
PLATFORMS = ["button", "switch"]
CARD_VERSION = "0.5.2"
DEVICE_MODELS = {"rf": "RF 433 MHz", "ir": "Hồng ngoại"}


async def async_setup(hass, config):
    """Serve only the bundled card, once per HA startup."""
    from homeassistant.components import frontend
    from homeassistant.components.http import StaticPathConfig

    url = "/smart_controller/smart-controller-card.js"
    path = Path(__file__).parent / "frontend" / "smart-controller-card.js"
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

    def __init__(self, hass, host, username, password):
        self.session = async_get_clientsession(hass)
        self.base = f"http://{host}"
        self.auth = BasicAuth(username or "admin", password)
        self.timeout = ClientTimeout(total=5)

    async def state(self):
        async with self.session.get(
            f"{self.base}/state", auth=self.auth, timeout=self.timeout, allow_redirects=False
        ) as response:
            response.raise_for_status()
            state = await response.json()
            if not isinstance(state, dict) or not isinstance(state.get("devices"), list):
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


def normalize_devices(state):
    """Return a stable list of devices and free-form buttons from gateway state."""
    devices = []
    raw = (state or {}).get("devices")
    if not isinstance(raw, list):
        return devices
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
                hold_ms = int(button.get("hold_ms", 0) or 0)
            except (KeyError, TypeError, ValueError):
                continue
            kind = str(button.get("kind") or "none")
            buttons.append({
                "id": btn_id,
                "name": str(button.get("name") or f"Nút {btn_id}"),
                "kind": kind,
                "learned": bool(button.get("learned", kind != "none")),
                "hold_ms": hold_ms,
            })
        devices.append({
            "id": dev_id,
            "name": str(item.get("name") or f"Thiết bị {dev_id}"),
            "type": dtype,
            "buttons": buttons,
        })
    return devices


def get_layout(coordinator):
    """Normalize and index the layout once per coordinator data snapshot."""
    data = coordinator.data
    cached = getattr(coordinator, "_layout_cache", None)
    if cached is not None and cached[0] is data:
        return cached[1]
    devices = normalize_devices(data)
    device_index = {device["id"]: device for device in devices}
    button_index = {}
    for device in devices:
        for button in device["buttons"]:
            button_index[(device["id"], button["id"])] = (device, button)
    snapshot = (devices, device_index, button_index)
    coordinator._layout_cache = (data, snapshot)
    return snapshot


def device_identifier(entry, dev):
    return f"{entry.entry_id}_dev_{dev['id']}"


def button_unique_id(entry, dev, button):
    return f"{entry.entry_id}_dev_{dev['id']}_btn_{button['id']}"


def switch_unique_id(entry, dev, button):
    return f"{entry.entry_id}_dev_{dev['id']}_btn_{button['id']}_sw"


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
            dev["id"], dev["name"], dev["type"],
            [(b["id"], b["name"], b["kind"], b["hold_ms"]) for b in dev["buttons"]],
        )
        for dev in devices
    ])


def sync_registries(hass, entry, devices):
    """Create/update devices and remove entities no longer present on the ESP."""
    registry = er.async_get(hass)
    device_registry = dr.async_get(hass)
    desired_identifiers = set()
    for dev in devices:
        ident = (DOMAIN, device_identifier(entry, dev))
        desired_identifiers.add(ident)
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

    desired_unique_ids = {
        button_unique_id(entry, dev, button)
        for dev in devices for button in dev["buttons"]
    } | {
        switch_unique_id(entry, dev, button)
        for dev in devices for button in dev["buttons"]
    }
    for entity in er.async_entries_for_config_entry(registry, entry.entry_id):
        if entity.platform != DOMAIN:
            continue
        if entity.unique_id not in desired_unique_ids:
            registry.async_remove(entity.entity_id)
            if entity.entity_id in hass.states.async_entity_ids():
                hass.states.async_remove(entity.entity_id)

    for device in dr.async_entries_for_config_entry(device_registry, entry.entry_id):
        if any(ident[0] == DOMAIN for ident in device.identifiers) and not (
            device.identifiers & desired_identifiers
        ):
            device_registry.async_remove_device(device.id)


async def async_setup_entry(hass, entry):
    gateway = Gateway(hass, entry.data["host"], entry.data.get("username", "admin"), entry.data["password"])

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
