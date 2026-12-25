"""Local integration for the Viet Phuong fan gateway."""
from datetime import timedelta
import logging
from pathlib import Path

from aiohttp import BasicAuth, ClientError, ClientTimeout
from homeassistant.helpers.aiohttp_client import async_get_clientsession
from homeassistant.helpers.update_coordinator import DataUpdateCoordinator, UpdateFailed

DOMAIN = "vietphuong_fan"
PLATFORMS = ["sensor", "button"]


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
        frontend.add_extra_js_url(hass, f"{url}?v=0.2.12")
    except Exception:
        logging.getLogger(__name__).exception(
            "Cannot register the dashboard card. Fan entities remain available"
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
    hass.data.setdefault(DOMAIN, {})[entry.entry_id] = (gateway, coordinator)
    await hass.config_entries.async_forward_entry_setups(entry, PLATFORMS)
    return True


async def async_unload_entry(hass, entry):
    unloaded = await hass.config_entries.async_unload_platforms(entry, PLATFORMS)
    if unloaded:
        hass.data[DOMAIN].pop(entry.entry_id)
    return unloaded


def device_info(entry, fan):
    return {
        "identifiers": {(DOMAIN, f"{entry.entry_id}_{fan}")},
        "name": f"Quạt {fan} Việt Phương",
        "manufacturer": "Việt Phương",
        "configuration_url": f"http://{entry.data['host']}",
    }


def device_info_ir(entry):
    return {
        "identifiers": {(DOMAIN, f"{entry.entry_id}_ir")},
        "name": "Điều khiển hồng ngoại",
        "manufacturer": "Việt Phương",
        "configuration_url": f"http://{entry.data['host']}",
    }
