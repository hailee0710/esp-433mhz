"""Set up from the Home Assistant integration dialog."""
import ipaddress

import voluptuous as vol
from aiohttp import ClientError, ClientResponseError
from homeassistant import config_entries
from homeassistant.helpers.selector import TextSelector, TextSelectorConfig, TextSelectorType

from . import DOMAIN, Gateway


class SmartControllerConfigFlow(config_entries.ConfigFlow, domain=DOMAIN):
    VERSION = 1

    async def async_step_user(self, user_input=None):
        errors = {}
        if user_input:
            try:
                host = str(ipaddress.IPv4Address(user_input["host"].strip()))
                await Gateway(self.hass, host, user_input["username"].strip(), user_input["password"]).state()
            except ClientResponseError as error:
                errors["base"] = "invalid_auth" if error.status in (401, 403) else "cannot_connect"
            except (ClientError, ValueError, TimeoutError):
                errors["base"] = "cannot_connect"
            else:
                await self.async_set_unique_id(host)
                self._abort_if_unique_id_configured()
                return self.async_create_entry(
                    title=f"Bộ điều khiển ({host})",
                    data={"host": host, "username": user_input["username"].strip(), "password": user_input["password"]},
                )
        return self.async_show_form(
            step_id="user",
            data_schema=vol.Schema({vol.Required("host"): str, vol.Required("username", default="admin"): str, vol.Required("password"): TextSelector(TextSelectorConfig(type=TextSelectorType.PASSWORD))}),
            errors=errors,
        )
