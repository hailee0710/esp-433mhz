"""Inferred speed and light from the gateway."""
from homeassistant.components.sensor import SensorEntity
from homeassistant.helpers.update_coordinator import CoordinatorEntity

from . import DOMAIN, device_info


async def async_setup_entry(hass, entry, async_add_entities):
    _, coordinator = hass.data[DOMAIN][entry.entry_id]
    async_add_entities(
        [FanStatus(coordinator, entry, 1, "speed", "Tốc độ"),
         FanStatus(coordinator, entry, 2, "speed", "Tốc độ"),
         FanStatus(coordinator, entry, 1, "light", "Đèn"),
         FanStatus(coordinator, entry, 2, "light", "Đèn")]
    )


class FanStatus(CoordinatorEntity, SensorEntity):
    _attr_has_entity_name = True

    def __init__(self, coordinator, entry, fan, field, name):
        super().__init__(coordinator)
        self.fan = fan
        self.gateway_host = entry.data["host"]
        self.field = field
        self._attr_name = name
        self._attr_unique_id = f"{entry.entry_id}_{fan}_{field}"
        self._attr_device_info = device_info(entry, fan)

    @property
    def native_value(self):
        state = self.coordinator.data
        value = state.get(f"fan{self.fan}_{self.field}", -1)
        if value < 0:
            if state.get(f"fan{self.fan}_source") == "tx_unconfirmed":
                return "Đã gửi · chưa xác nhận"
            return "Chưa biết"
        if value == 0:
            return "Tắt"
        return "Bật" if self.field == "light" else f"Số {value}"


    @property
    def extra_state_attributes(self):
        state = self.coordinator.data
        attributes = {
            "vietphuong_gateway": self.gateway_host,
            "vietphuong_fan": self.fan,
            "vietphuong_field": self.field,
        }
        if self.field == "speed":
            attributes["requested_speed"] = state.get(f"fan{self.fan}_requested_speed", -1)
            attributes["reported_speed"] = state.get(f"fan{self.fan}_speed", -1)
        return attributes
