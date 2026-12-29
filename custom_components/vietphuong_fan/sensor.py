"""Inferred speed and light for fan devices."""
from homeassistant.components.sensor import SensorEntity
from homeassistant.helpers.update_coordinator import CoordinatorEntity

from . import DOMAIN, device_info, get_layout, sensor_unique_id


async def async_setup_entry(hass, entry, async_add_entities):
    data = hass.data[DOMAIN][entry.entry_id]
    coordinator = data["coordinator"]
    entities = []
    for dev in get_layout(coordinator)[0]:
        if dev["type"] != "fan":
            continue
        for field, name in (("speed", "Tốc độ"), ("light", "Đèn")):
            entities.append(FanStatus(coordinator, entry, dev, field, name))
    async_add_entities(entities)


class FanStatus(CoordinatorEntity, SensorEntity):
    _attr_has_entity_name = True

    def __init__(self, coordinator, entry, dev, field, name):
        super().__init__(coordinator)
        self._entry = entry
        self._dev_id = dev["id"]
        self._legacy = bool(dev.get("_legacy"))
        self._fan = dev.get("fan", 0)
        self._field = field
        self._attr_name = name
        self._attr_unique_id = sensor_unique_id(entry, dev, field)
        self._attr_device_info = device_info(entry, dev)

    def _current_dev(self):
        _, device_index, _ = get_layout(self.coordinator)
        return device_index.get((self._legacy, self._dev_id))

    @property
    def native_value(self):
        state = self.coordinator.data or {}
        fan = self._fan + 1
        value = state.get(f"fan{fan}_{self._field}", -1)
        if value < 0:
            if state.get(f"fan{fan}_source") == "tx_unconfirmed":
                return "Đã gửi · chưa xác nhận"
            return "Chưa biết"
        if value == 0:
            return "Tắt"
        return "Bật" if self._field == "light" else f"Số {value}"

    @property
    def extra_state_attributes(self):
        state = self.coordinator.data or {}
        fan = self._fan + 1
        dev = self._current_dev()
        attributes = {
            "vietphuong_gateway": self._entry.data["host"],
            "vietphuong_device_id": self._dev_id,
            "vietphuong_device_name": dev["name"] if dev else None,
            "vietphuong_device_type": "fan",
            "vietphuong_fan": fan,
            "vietphuong_field": self._field,
        }
        if self._field == "speed":
            attributes["requested_speed"] = state.get(f"fan{fan}_requested_speed", -1)
            attributes["reported_speed"] = state.get(f"fan{fan}_speed", -1)
        return attributes
