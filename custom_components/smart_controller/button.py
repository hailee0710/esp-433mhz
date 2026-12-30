"""Dynamic command buttons mirrored from the gateway layout."""
from aiohttp import ClientError
from homeassistant.components.button import ButtonEntity
from homeassistant.exceptions import HomeAssistantError
from homeassistant.helpers.update_coordinator import CoordinatorEntity

from . import DOMAIN, button_unique_id, device_info, get_layout


async def async_setup_entry(hass, entry, async_add_entities):
    data = hass.data[DOMAIN][entry.entry_id]
    gateway, coordinator = data["gateway"], data["coordinator"]
    entities = []
    for dev in get_layout(coordinator)[0]:
        for button in dev["buttons"]:
            entities.append(GatewayButton(gateway, coordinator, entry, dev, button))
    async_add_entities(entities)


class GatewayButton(CoordinatorEntity, ButtonEntity):
    _attr_has_entity_name = True

    def __init__(self, gateway, coordinator, entry, dev, button):
        super().__init__(coordinator)
        self.gateway = gateway
        self._entry = entry
        self._dev_id = dev["id"]
        self._btn_id = button["id"]
        self._fallback_name = button["name"]
        self._attr_unique_id = button_unique_id(entry, dev, button)
        self._attr_device_info = device_info(entry, dev)
        self._attr_icon = "mdi:radio-tower" if dev["type"] == "rf" else "mdi:remote"

    def _current(self):
        _, _, button_index = get_layout(self.coordinator)
        return button_index.get((self._dev_id, self._btn_id), (None, None))

    @property
    def name(self):
        _, button = self._current()
        return button["name"] if button else self._fallback_name

    @property
    def available(self):
        if not super().available:
            return False
        _, button = self._current()
        return bool(button and button.get("learned"))

    @property
    def extra_state_attributes(self):
        dev, button = self._current()
        attributes = {
            "smart_controller_gateway": self._entry.data["host"],
            "smart_controller_device_id": self._dev_id,
            "smart_controller_button_id": self._btn_id,
            "smart_controller_button_name": button["name"] if button else self._fallback_name,
        }
        if dev and button:
            state = self.coordinator.data or {}
            try:
                hold_btn = int(state.get("tx_hold_btn", 0) or 0)
                hold_ms = max(0, int(state.get("tx_hold_ms", 0) or 0))
            except (TypeError, ValueError):
                hold_btn, hold_ms = 0, 0
            holding = hold_btn == self._btn_id and hold_ms > 0
            attributes.update({
                "smart_controller_device_name": dev["name"],
                "smart_controller_device_type": dev["type"],
                "smart_controller_kind": button.get("kind", "none"),
                "smart_controller_learned": button.get("learned", False),
                "smart_controller_hold_ms": int(button.get("hold_ms", 0) or 0),
                "smart_controller_holding": holding,
                "smart_controller_hold_remaining_ms": hold_ms if holding else 0,
            })
        return attributes

    async def async_press(self):
        dev, button = self._current()
        if not dev or not button:
            raise HomeAssistantError("Nút này không còn trên thiết bị.")
        if not button.get("learned"):
            raise HomeAssistantError("Nút chưa học mã.")
        state = self.coordinator.data or {}
        try:
            if int(state.get("tx_hold_btn", 0) or 0) > 0 and int(state.get("tx_hold_ms", 0) or 0) > 0:
                raise HomeAssistantError("Đang phát lệnh giữ, thử lại sau.")
        except (TypeError, ValueError):
            pass
        try:
            await self.gateway.send(f"txbtn:{self._btn_id}")
        except ValueError as error:
            raise HomeAssistantError(str(error)) from error
        except (ClientError, TimeoutError) as error:
            raise HomeAssistantError("Không kết nối được ESP") from error
        await self.coordinator.async_request_refresh()
