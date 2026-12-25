"""Fan and infrared commands."""
from aiohttp import ClientError
from homeassistant.components.button import ButtonEntity
from homeassistant.exceptions import HomeAssistantError
from homeassistant.helpers import entity_registry as er
from homeassistant.helpers.update_coordinator import CoordinatorEntity

from . import DOMAIN, device_info, device_info_ir

IR_SLOTS = 32


async def async_setup_entry(hass, entry, async_add_entities):
    gateway, coordinator = hass.data[DOMAIN][entry.entry_id]
    fan1 = [(0,"Tắt quạt"), *((i,f"Số {i}") for i in range(1,7)), (7,"Tắt tất cả"), (8,"Đảo đèn")]
    fan2 = [(9,"Tắt quạt"), *((9+i,f"Số {i}") for i in range(1,7)), (16,"Tắt tất cả"), (17,"Đảo đèn")]
    async_add_entities([
        FanCommand(gateway, coordinator, entry, fan, command, name)
        for fan, commands in ((1, fan1), (2, fan2)) for command, name in commands
    ])

    registry_slots = set()
    registry = er.async_get(hass)
    prefix = f"{entry.entry_id}_txir_"
    for entity in er.async_entries_for_config_entry(registry, entry.entry_id):
        if entity.unique_id.startswith(prefix):
            suffix = entity.unique_id[len(prefix):]
            if suffix.isdigit() and int(suffix) < IR_SLOTS:
                registry_slots.add(int(suffix))

    known_ir = set()

    def new_ir_entities(extra_slots=()):
        mask = (coordinator.data or {}).get("ir_mask", 0) or 0
        entities = []
        for slot in range(IR_SLOTS):
            if slot in known_ir:
                continue
            if ((mask >> slot) & 1) or slot in extra_slots:
                known_ir.add(slot)
                entities.append(IrCommand(gateway, coordinator, entry, slot))
        return entities

    initial = new_ir_entities(registry_slots)
    if initial:
        async_add_entities(initial)

    def on_update():
        entities = new_ir_entities()
        if entities:
            async_add_entities(entities)

    entry.async_on_unload(coordinator.async_add_listener(on_update))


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


class IrCommand(CoordinatorEntity, ButtonEntity):
    _attr_has_entity_name = True
    _attr_icon = "mdi:remote"

    def __init__(self, gateway, coordinator, entry, slot):
        super().__init__(coordinator)
        self.gateway = gateway
        self.slot = slot
        self.command = f"txir_{slot}"
        self._attr_unique_id = f"{entry.entry_id}_{self.command}"
        self._attr_device_info = device_info_ir(entry)

    @property
    def name(self):
        names = (self.coordinator.data or {}).get("ir_names") or ()
        value = names[self.slot] if self.slot < len(names) else None
        return value or f"Lệnh {self.slot + 1}"

    @property
    def available(self):
        if not super().available:
            return False
        mask = (self.coordinator.data or {}).get("ir_mask", 0) or 0
        return bool((mask >> self.slot) & 1)

    async def async_press(self):
        try:
            await self.gateway.send(self.command)
        except ValueError as error:
            raise HomeAssistantError(str(error)) from error
        except (ClientError, TimeoutError) as error:
            raise HomeAssistantError("Không kết nối được ESP") from error
        await self.coordinator.async_request_refresh()
