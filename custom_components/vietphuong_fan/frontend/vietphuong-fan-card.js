const rotor = `<svg class="rotor" viewBox="0 0 64 64" aria-hidden="true">
  <path d="M31 28C24 24 22 17 25 10C30 0 46 6 46 14C46 20 38 24 35 29Z"/>
  <path d="M31 28C24 24 22 17 25 10C30 0 46 6 46 14C46 20 38 24 35 29Z" transform="rotate(120 32 32)"/>
  <path d="M31 28C24 24 22 17 25 10C30 0 46 6 46 14C46 20 38 24 35 29Z" transform="rotate(240 32 32)"/>
  <circle cx="32" cy="32" r="6"/></svg>`;

const esc = (value) => String(value ?? "").replace(/[&<>"']/g, (ch) => (
  {"&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;"}[ch]
));

const TYPE_NAMES = {
  fan: "Quạt 433 MHz",
  switch: "Công tắc 433 MHz",
  ir: "Hồng ngoại",
};

class SmartGatewayCard extends HTMLElement {
  static getStubConfig() { return {}; }

  setConfig(config) {
    this.config = config || {};
    this._setup();
    this._signature = null;
    if (this._hass) this.renderStates();
  }

  _setup() {
    if (this.shadowRoot) return;
    const root = this.attachShadow({mode: "open"});
    root.addEventListener("click", (event) => {
      const button = event.target.closest("button[data-entity]");
      if (button && !button.disabled) this.press(button);
    });
  }

  set hass(value) {
    this._hass = value;
    if (this.shadowRoot) this.renderStates();
  }

  getCardSize() { return 5; }

  buildModel() {
    if (!this._hass) return null;
    const entities = Object.values(this._hass.states);
    const gateway = this.config.host ||
      entities.find((entity) => entity.attributes.vietphuong_gateway)
        ?.attributes.vietphuong_gateway;
    if (!gateway) return {gateway: null, devices: []};
    const matching = entities.filter((entity) => entity.attributes.vietphuong_gateway === gateway);
    const devices = new Map();
    const ensure = (id, attributes) => {
      const key = String(id);
      if (!devices.has(key)) {
        devices.set(key, {
          id,
          name: attributes.vietphuong_device_name || "Thiết bị",
          type: attributes.vietphuong_device_type || "ir",
          fan: 0,
          buttons: [],
          sensors: {},
        });
      }
      const device = devices.get(key);
      if (attributes.vietphuong_device_name) device.name = attributes.vietphuong_device_name;
      if (attributes.vietphuong_device_type) device.type = attributes.vietphuong_device_type;
      if (device.type === "fan" && attributes.vietphuong_fan !== undefined) {
        const fan = Number(attributes.vietphuong_fan);
        if (Number.isFinite(fan)) device.fan = fan - 1;
      }
      return device;
    };
    for (const entity of matching) {
      const attributes = entity.attributes;
      if (attributes.vietphuong_device_id === undefined) continue;
      if (entity.entity_id.startsWith("sensor.") && attributes.vietphuong_field) {
        const device = ensure(attributes.vietphuong_device_id, attributes);
        device.type = "fan";
        device.sensors[attributes.vietphuong_field] = entity.entity_id;
      }
    }
    for (const entity of matching) {
      const attributes = entity.attributes;
      if (!entity.entity_id.startsWith("button.") || attributes.vietphuong_button_id === undefined) continue;
      const device = ensure(attributes.vietphuong_device_id, attributes);
      device.buttons.push({
        entity_id: entity.entity_id,
        name: attributes.vietphuong_button_name || attributes.friendly_name || entity.entity_id,
        role: attributes.vietphuong_role === undefined ? null : Number(attributes.vietphuong_role),
        button_id: attributes.vietphuong_button_id,
      });
    }
    const list = [...devices.values()].map((device) => {
      device.buttons.sort((a, b) =>
        Number(a.button_id) - Number(b.button_id) ||
        (a.entity_id < b.entity_id ? -1 : a.entity_id > b.entity_id ? 1 : 0));
      return device;
    });
    list.sort((a, b) => Number(a.id) - Number(b.id));
    return {gateway, devices: list};
  }

  signature(model) {
    if (!model) return "";
    return JSON.stringify({
      gateway: model.gateway,
      devices: model.devices.map((device) => [
        device.id, device.name, device.type, device.fan,
        device.sensors.speed || "", device.sensors.light || "",
        device.buttons.map((button) => [button.entity_id, button.name, button.role, button.button_id]),
      ]),
    });
  }

  renderStates() {
    if (!this._hass || !this.shadowRoot) return;
    const model = this.buildModel();
    const signature = this.signature(model);
    if (signature !== this._signature) {
      this._signature = signature;
      this._model = model;
      this.shadowRoot.innerHTML = this._styles() + this._markup(model);
    } else {
      this._model = model;
    }
    const root = this.shadowRoot;
    const notice = root.querySelector(".notice");
    if (notice) notice.textContent = this._notice || "";
    if (!model) return;
    for (const section of root.querySelectorAll("[data-device]")) {
      const device = model.devices.find((item) => String(item.id) === section.dataset.device);
      if (!device) continue;
      if (device.type === "fan") {
        const speed = device.sensors.speed ? this._hass.states[device.sensors.speed] : null;
        const light = device.sensors.light ? this._hass.states[device.sensors.light] : null;
        const online = speed && !["unknown", "unavailable"].includes(speed.state);
        let actual = online ? Number(speed.attributes.reported_speed ?? -1) : -1;
        let requested = online ? Number(speed.attributes.requested_speed ?? -1) : -1;
        if (!Number.isFinite(actual)) actual = -1;
        if (!Number.isFinite(requested)) requested = -1;
        const pending = actual < 0 && requested >= 0;
        const shown = pending ? requested : actual;
        section.classList.toggle("running", shown > 0);
        section.style.setProperty("--period", `${1.9 - 0.22 * Math.max(0, shown)}s`);
        const stateEl = section.querySelector(".state");
        if (stateEl) {
          stateEl.textContent = pending
            ? `${shown === 0 ? "Đã gửi Tắt" : "Đã gửi Số " + shown} · chưa xác nhận`
            : online ? speed.state : "Chưa có trạng thái";
        }
        const lightEl = section.querySelector(".light");
        if (lightEl) {
          lightEl.textContent = "Đèn · " + (
            light && !["unknown", "unavailable"].includes(light.state) ? light.state : "Chưa biết"
          );
        }
        for (const button of section.querySelectorAll("button[data-entity]")) {
          this.updateButton(button);
          const role = button.dataset.role === "" ? null : Number(button.dataset.role);
          let pressed = false;
          if (role !== null && Number.isFinite(role)) {
            if (role >= 1 && role <= 6) pressed = role === shown;
            else if (role === 0) pressed = shown === 0;
          }
          button.setAttribute("aria-pressed", String(pressed));
        }
      } else {
        for (const button of section.querySelectorAll("button[data-entity]")) this.updateButton(button);
      }
    }
  }

  updateButton(button) {
    const entity = this._hass?.states[button.dataset.entity];
    const learned = entity?.attributes?.vietphuong_learned;
    button.disabled = !entity || entity.state === "unavailable" || learned === false || this.sending === true;
  }

  async press(button) {
    const entityId = button.dataset.entity;
    const entity = this._hass?.states[entityId];
    if (!entity || this.sending) return;
    if (button.dataset.confirm && !confirm(button.dataset.confirm)) return;
    this.sending = true;
    this.renderStates();
    try {
      await this._hass.callService("button", "press", {entity_id: entityId});
      this._notice = "Đã gửi lệnh.";
    } catch (error) {
      this._notice = error?.message || "Gửi lệnh thất bại.";
    } finally {
      this.sending = false;
      this.renderStates();
    }
  }

  _buttonMarkup(button) {
    const role = button.role === null || !Number.isFinite(button.role) ? "" : String(button.role);
    const confirm = role === "7" ? "Tắt quạt và đèn?" : "";
    return `<button data-entity="${esc(button.entity_id)}" data-role="${role}"` +
      `${confirm ? ` data-confirm="${esc(confirm)}"` : ""} aria-pressed="false">${esc(button.name)}</button>`;
  }

  _deviceMarkup(device) {
    if (device.type === "fan") {
      const speeds = device.buttons
        .filter((button) => button.role >= 1 && button.role <= 6)
        .sort((a, b) => a.role - b.role);
      const others = device.buttons.filter((button) => !(button.role >= 1 && button.role <= 6));
      return `<section class="device fan" data-device="${esc(device.id)}">
        <div class="top"><div class="ring">${rotor}</div><div>
          <h3>${esc(device.name)}</h3><p class="state">Chưa biết</p><p class="light">Đèn · Chưa biết</p>
        </div></div>
        ${speeds.length ? `<div class="speeds">${speeds.map((button) => this._buttonMarkup(button)).join("")}</div>` : ""}
        ${others.length ? `<div class="commands">${others.map((button) => this._buttonMarkup(button)).join("")}</div>` : ""}
      </section>`;
    }
    return `<section class="device plain" data-device="${esc(device.id)}">
      <div class="top plain-head"><div>
        <h3>${esc(device.name)}</h3><p class="state">${esc(TYPE_NAMES[device.type] || "Thiết bị")}</p>
      </div></div>
      <div class="commands">${device.buttons.map((button) => this._buttonMarkup(button)).join("")}</div>
    </section>`;
  }

  _markup(model) {
    const title = this.config.title || "Bộ điều khiển";
    if (!model || !model.devices.length) {
      return `<ha-card><h2>${esc(title)}</h2>
        <div class="empty">Chưa có thiết bị. Thêm thiết bị trên trang web của ESP.</div>
        <p class="notice" role="status"></p></ha-card>`;
    }
    return `<ha-card><h2>${esc(title)}</h2>
      <div class="cards">${model.devices.map((device) => this._deviceMarkup(device)).join("")}</div>
      <p class="notice" role="status"></p></ha-card>`;
  }

  _styles() {
    return `<style>
      :host{--gold:#ffd15c;display:block}
      ha-card{background:#101c29;color:#eef5fb;padding:16px;border-radius:20px;font:inherit}
      h2,h3,p{margin:0}
      h2{font-size:22px;margin-bottom:12px}
      .cards{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,290px),1fr));gap:12px}
      section{background:#182838;border:1px solid #34495c;border-radius:15px;padding:14px}
      .top{display:flex;align-items:center;gap:12px;min-height:72px}
      .top.plain-head{min-height:0;margin-bottom:2px}
      .ring{background:#203548;color:#9ab0c3;width:64px;height:64px;border-radius:50%;display:grid;place-items:center;flex:none}
      .rotor{width:46px;fill:currentColor;transform-origin:center}
      .running .ring{color:var(--gold);background:#423624}
      .running .rotor{animation:rotate var(--period,1.2s) linear infinite}
      @keyframes rotate{to{transform:rotate(360deg)}}
      @media(prefers-reduced-motion:reduce){.running .rotor{animation:none}}
      .state,.light{font-size:13px;color:#c5d4e1;margin-top:3px}
      .speeds,.commands{display:grid;gap:5px;margin-top:10px}
      .speeds{grid-template-columns:repeat(6,minmax(0,1fr))}
      .commands{grid-template-columns:repeat(3,minmax(0,1fr))}
      button{background:#22384a;color:#eef5fb;border:1px solid #3c5367;border-radius:8px;min-height:43px;padding:3px;cursor:pointer;font:inherit;font-size:13px;overflow-wrap:anywhere}
      button[aria-pressed=true]{background:var(--gold);border-color:var(--gold);color:#221909;font-weight:700}
      button:disabled{opacity:.45;cursor:default}
      .notice{color:#ffd884;min-height:18px;margin-top:8px;font-size:13px}
      .empty{color:#c5d4e1;font-size:14px;padding:8px 0}
    </style>`;
  }
}

if (!customElements.get("vietphuong-fan-card")) customElements.define("vietphuong-fan-card", SmartGatewayCard);
window.customCards = window.customCards || [];
if (!window.customCards.some((card) => card.type === "vietphuong-fan-card")) {
  window.customCards.push({
    type: "vietphuong-fan-card",
    name: "Bộ điều khiển thông minh",
    description: "Điều khiển thiết bị 433 MHz và hồng ngoại",
  });
}
