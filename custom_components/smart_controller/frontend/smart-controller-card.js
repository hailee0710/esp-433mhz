const esc = (value) => String(value ?? "").replace(/[&<>"']/g, (ch) => (
  {"&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;"}[ch]
));

const TYPE_NAMES = {
  rf: "RF 433 MHz",
  ir: "Hồng ngoại",
};

function holdLabel(ms) {
  if (!ms) return "";
  if (ms >= 1000) {
    const s = ms / 1000;
    return `${Number.isInteger(s) ? s : s.toFixed(1)}s`;
  }
  return `${ms}ms`;
}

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
      entities.find((entity) => entity.attributes.smart_controller_gateway)
        ?.attributes.smart_controller_gateway;
    if (!gateway) return {gateway: null, devices: []};
    const matching = entities.filter((entity) => entity.attributes.smart_controller_gateway === gateway);
    const devices = new Map();
    const ensure = (id, attributes) => {
      const key = String(id);
      if (!devices.has(key)) {
        devices.set(key, {
          id,
          name: attributes.smart_controller_device_name || "Thiết bị",
          type: attributes.smart_controller_device_type || "rf",
          buttons: [],
        });
      }
      const device = devices.get(key);
      if (attributes.smart_controller_device_name) device.name = attributes.smart_controller_device_name;
      if (attributes.smart_controller_device_type) device.type = attributes.smart_controller_device_type;
      return device;
    };
    for (const entity of matching) {
      const attributes = entity.attributes;
      if (!entity.entity_id.startsWith("button.") ||
          attributes.smart_controller_device_id === undefined ||
          attributes.smart_controller_button_id === undefined) continue;
      const device = ensure(attributes.smart_controller_device_id, attributes);
      device.buttons.push({
        entity_id: entity.entity_id,
        name: attributes.smart_controller_button_name || attributes.friendly_name || entity.entity_id,
        hold_ms: Number(attributes.smart_controller_hold_ms || 0),
        button_id: attributes.smart_controller_button_id,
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
        device.id, device.name, device.type,
        device.buttons.map((button) => [button.entity_id, button.name, button.hold_ms, button.button_id]),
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
    let anyHold = false;
    for (const entity of Object.values(this._hass.states)) {
      const attrs = entity.attributes || {};
      if (attrs.smart_controller_holding && Number(attrs.smart_controller_hold_remaining_ms || 0) > 0) {
        anyHold = true;
        break;
      }
    }
    for (const button of root.querySelectorAll("button[data-entity]")) this.updateButton(button, anyHold);
  }

  updateButton(button, anyHold = false) {
    const entity = this._hass?.states[button.dataset.entity];
    const attrs = entity?.attributes || {};
    const learned = attrs.smart_controller_learned;
    const remaining = Number(attrs.smart_controller_hold_remaining_ms || 0);
    const holding = !!attrs.smart_controller_holding && remaining > 0;
    const holdBadge = button.querySelector(".hold");
    if (holdBadge && button.dataset.holdMs) {
      holdBadge.textContent = holding
        ? `${Math.max(1, Math.ceil(remaining / 1000))}s`
        : holdLabel(Number(button.dataset.holdMs));
    }
    button.classList.toggle("holding", holding);
    button.disabled = !entity || entity.state === "unavailable" || learned === false ||
      this.sending === true || anyHold;
  }

  async press(button) {
    const entityId = button.dataset.entity;
    const entity = this._hass?.states[entityId];
    if (!entity || this.sending) return;
    this.sending = true;
    this.renderStates();
    try {
      await this._hass.callService("button", "press", {entity_id: entityId});
      this._notice = button.dataset.hold === "1" ? "Đang phát lệnh giữ…" : "Đã gửi lệnh.";
    } catch (error) {
      this._notice = error?.message || "Gửi lệnh thất bại.";
    } finally {
      this.sending = false;
      this.renderStates();
    }
  }

  _buttonMarkup(button) {
    const hold = button.hold_ms > 0;
    return `<button data-entity="${esc(button.entity_id)}" data-hold="${hold ? "1" : "0"}" ` +
      `${hold ? `data-hold-ms="${button.hold_ms}"` : ""}>` +
      `<span>${esc(button.name)}</span>${hold ? `<span class="hold">${esc(holdLabel(button.hold_ms))}</span>` : ""}</button>`;
  }

  _deviceMarkup(device) {
    return `<section class="device" data-device="${esc(device.id)}">
      <div class="top"><div>
        <h3>${esc(device.name)}</h3>
        <p class="state">${esc(TYPE_NAMES[device.type] || "Thiết bị")}</p>
      </div></div>
      <div class="commands">${device.buttons.length
        ? device.buttons.map((button) => this._buttonMarkup(button)).join("")
        : `<p class="empty">Chưa có nút.</p>`}</div>
    </section>`;
  }

  _markup(model) {
    const title = this.config.title || "Bộ điều khiển";
    if (!model || !model.devices.length) {
      return `<ha-card><h2>${esc(title)}</h2>
        <div class="empty">Chưa có thiết bị. Thêm thiết bị RF/IR trên trang web của ESP.</div>
        <p class="notice" role="status"></p></ha-card>`;
    }
    return `<ha-card><h2>${esc(title)}</h2>
      <div class="cards">${model.devices.map((device) => this._deviceMarkup(device)).join("")}</div>
      <p class="notice" role="status"></p></ha-card>`;
  }

  _styles() {
    return `<style>
      :host{--accent:#f0f0f0;display:block}
      ha-card{background:#0a0a0a;color:#f2f2f2;padding:16px;border-radius:20px;font:inherit}
      h2,h3,p{margin:0}
      h2{font-size:22px;margin-bottom:12px}
      .cards{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,290px),1fr));gap:12px}
      section{background:#141414;border:1px solid #2c2c2c;border-radius:15px;padding:14px}
      .top{display:flex;align-items:center;gap:12px;margin-bottom:2px}
      .state{font-size:13px;color:#bdbdbd;margin-top:3px}
      .commands{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:5px;margin-top:10px}
      .commands .empty{grid-column:1/-1}
      button{background:#222222;color:#f2f2f2;border:1px solid #3a3a3a;border-radius:8px;min-height:43px;padding:3px 6px;cursor:pointer;font:inherit;font-size:13px;overflow-wrap:anywhere;display:flex;align-items:center;justify-content:center;gap:4px;flex-wrap:wrap}
      button .hold{font-size:10px;font-weight:700;color:#f2f2f2;border:1px solid #4a4a4a;border-radius:6px;padding:1px 4px;line-height:1.3}
      button.holding{background:#333333;border-color:var(--accent);color:#ffffff}
      button:disabled{opacity:.45;cursor:default}
      .notice{color:#f2d27a;min-height:18px;margin-top:8px;font-size:13px}
      .empty{color:#bdbdbd;font-size:14px;padding:8px 0}
    </style>`;
  }
}

if (!customElements.get("smart-controller-card")) customElements.define("smart-controller-card", SmartGatewayCard);
window.customCards = window.customCards || [];
if (!window.customCards.some((card) => card.type === "smart-controller-card")) {
  window.customCards.push({
    type: "smart-controller-card",
    name: "Bộ điều khiển thông minh",
    description: "Điều khiển thiết bị RF 433 MHz và hồng ngoại",
  });
}
