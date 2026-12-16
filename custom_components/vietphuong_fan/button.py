"""Manual fan commands."""
from aiohttp import ClientError
from homeassistant.components.button import ButtonEntity
from homeassistant.exceptions import HomeAssistantError
from homeassistant.helpers.update_coordinator import CoordinatorEntity

from . import DOMAIN, device_info


async def async_setup_entry(hass, entry, async_add_entities):
    gateway, coordinator = hass.data[DOMAIN][entry.entry_id]
    fan1 = [(0,"Tắt quạt"), *((i,f"Số {i}") for i in range(1,7)), (7,"Tắt tất cả"), (8,"Đảo đèn")]
    fan2 = [(9,"Tắt quạt"), *((9+i,f"Số {i}") for i in range(1,7)), (16,"Tắt tất cả"), (17,"Đảo đèn")]
    async_add_entities([
        FanCommand(gateway, coordinator, entry, fan, command, name)
        for fan, commands in ((1, fan1), (2, fan2)) for command, name in commands
    ])


class FanCommand(CoordinatorEntity, ButtonEntity):
    _attr_has_entity_name = True

    def __init__(self, gateway, coordinator, entry, fan, command, name):
        super().__init__(coordinator)
        self.gateway = gateway
        self._attr_extra_state_attributes = {
            "vietphuong_gateway": entry.data["host"],
            "vietphuong_command": command,
        }
        self.command = f"tx_{command}"
        self._attr_name = name
        self._attr_unique_id = f"{entry.entry_id}_{self.command}"
        self._attr_device_info = device_info(entry, fan)

    async def async_press(self):
        try:
            await self.gateway.send(self.command)
        except ValueError as error:
            raise HomeAssistantError(str(error)) from error
        except (ClientError, TimeoutError) as error:
            raise HomeAssistantError("Không kết nối được ESP") from error
        await self.coordinator.async_request_refresh()
