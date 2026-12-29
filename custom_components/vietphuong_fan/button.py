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
        self._legacy = bool(dev.get("_legacy"))
        self._btn_id = button["id"]
        self._fallback_name = button["name"]
        self._attr_unique_id = button_unique_id(entry, dev, button)
        self._attr_device_info = device_info(entry, dev)
        self._attr_icon = "mdi:fan" if dev["type"] == "fan" else "mdi:remote"

    def _current(self):
        _, _, button_index = get_layout(self.coordinator)
        return button_index.get((self._legacy, self._dev_id, self._btn_id), (None, None))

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
            "vietphuong_gateway": self._entry.data["host"],
            "vietphuong_device_id": self._dev_id,
            "vietphuong_button_id": self._btn_id,
            "vietphuong_button_name": button["name"] if button else self._fallback_name,
        }
        if dev and button:
            attributes.update({
                "vietphuong_device_name": dev["name"],
                "vietphuong_device_type": dev["type"],
                "vietphuong_slot": button["slot"],
                "vietphuong_learned": button.get("learned", False),
            })
            if dev["type"] == "fan":
                attributes["vietphuong_role"] = button.get("role", button["slot"] % 9)
                attributes["vietphuong_fan"] = dev.get("fan", 0) + 1
                attributes["vietphuong_command"] = button["slot"]
        return attributes

    async def async_press(self):
        dev, button = self._current()
        if not dev or not button:
            raise HomeAssistantError("Nút này không còn trên thiết bị.")
        if not button.get("learned"):
            raise HomeAssistantError("Nút chưa học mã.")
        if dev["type"] == "fan":
            command = f"tx_{button['slot']}"
        elif dev["type"] == "switch":
            command = f"txsw_{button['slot']}"
        else:
            command = f"txir_{button['slot']}"
        try:
            await self.gateway.send(command)
        except ValueError as error:
            raise HomeAssistantError(str(error)) from error
        except (ClientError, TimeoutError) as error:
            raise HomeAssistantError("Không kết nối được ESP") from error
        await self.coordinator.async_request_refresh()
