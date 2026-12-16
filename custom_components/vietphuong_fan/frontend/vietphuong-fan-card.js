const rotor = `<svg class="rotor" viewBox="0 0 64 64" aria-hidden="true">
  <path d="M31 28C24 24 22 17 25 10C30 0 46 6 46 14C46 20 38 24 35 29Z"/>
  <path d="M31 28C24 24 22 17 25 10C30 0 46 6 46 14C46 20 38 24 35 29Z" transform="rotate(120 32 32)"/>
  <path d="M31 28C24 24 22 17 25 10C30 0 46 6 46 14C46 20 38 24 35 29Z" transform="rotate(240 32 32)"/>
  <circle cx="32" cy="32" r="6"/></svg>`;

class VietPhuongFanCard extends HTMLElement {
  static getStubConfig() { return {}; }
  setConfig(config) {
    this.config = config;
    if (!this.shadowRoot) {
      const root = this.attachShadow({mode: "open"});
      root.innerHTML = `<style>
        :host{--gold:#ffd15c;display:block}
        ha-card{background:#101c29;color:#eef5fb;padding:16px;border-radius:20px;font:inherit}
        h2,h3,p{margin:0}
        h2{font-size:22px;margin-bottom:12px}
        .cards{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,290px),1fr));gap:12px}
        section{background:#182838;border:1px solid #34495c;border-radius:15px;padding:14px}
        .top{display:flex;align-items:center;gap:12px;min-height:72px}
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
        button{background:#22384a;color:#eef5fb;border:1px solid #3c5367;border-radius:8px;min-height:43px;padding:3px;cursor:pointer;font:inherit;font-size:13px}
        button[aria-pressed=true]{background:var(--gold);border-color:var(--gold);color:#221909;font-weight:700}
        button:disabled{opacity:.45;cursor:default}
        .notice{color:#ffd884;min-height:18px;margin-top:8px;font-size:13px}
      </style><ha-card><h2>Quạt thông minh</h2><div class="cards">${[1,2].map(fan => {
        const offset=fan===1?0:9;
        return `<section data-fan="${fan}"><div class="top"><div class="ring">${rotor}</div><div>
          <h3>Quạt ${fan}</h3><p class="state">Chưa biết</p><p class="light">Đèn · Chưa biết</p></div></div>
          <div class="speeds">${Array.from({length:6},(_,i)=>`<button data-command="${offset+i+1}" data-speed="${i+1}" aria-label="Số ${i+1}" aria-pressed="false">${i+1}</button>`).join("")}</div>
          <div class="commands"><button data-command="${offset}">Tắt quạt</button><button data-command="${offset+8}">Đảo đèn</button><button data-command="${offset+7}" data-confirm>Tắt tất cả</button></div></section>`;
      }).join("")}</div><p class="notice" role="status"></p></ha-card>`;
      root.addEventListener("click", (event) => {
        const button=event.target.closest("button[data-command]");
        if (button && !button.disabled) this.press(button);
      });
    }
    this.renderStates();
  }

  set hass(value) {
    this._hass=value;
    this.renderStates();
  }

  getCardSize() { return 5; }

  renderStates() {
    if (!this._hass || !this.shadowRoot) return;
    const entities=Object.values(this._hass.states);
    const gateway=this.config.host || entities.find(entity => entity.attributes.vietphuong_gateway)?.attributes.vietphuong_gateway;
    const available=entities.filter(entity=>gateway && entity.attributes.vietphuong_gateway===gateway);
    this.buttons=new Map(available.filter(entity=>entity.entity_id.startsWith("button."))
      .map(entity=>[entity.attributes.vietphuong_command,entity]));
    for(const card of this.shadowRoot.querySelectorAll("[data-fan]")){
      const fan=Number(card.dataset.fan);
      const sensor=(key)=>available.find(entity=>entity.attributes.vietphuong_fan===fan && entity.attributes.vietphuong_field===key);
      const speed=sensor("speed"),light=sensor("light");
      const online=speed && !["unknown","unavailable"].includes(speed.state);
      const actual=online?Number(speed.attributes.reported_speed):-1;
      const requested=online?Number(speed.attributes.requested_speed):-1;
      const pending=actual<0 && requested>=0;
      const shown=pending?requested:actual;
      card.classList.toggle("running",shown>0);
      card.style.setProperty("--period",`${1.9-.22*Math.max(0,shown)}s`);
      card.querySelector(".state").textContent=pending
        ? `${shown===0?"Đã gửi Tắt":"Đã gửi Số "+shown} · chưa xác nhận`
        : online?speed.state:"Chưa có trạng thái";
      card.querySelector(".light").textContent="Đèn · "+(light&&!["unknown","unavailable"].includes(light.state)?light.state:"Chưa biết");
      for(const button of card.querySelectorAll("button")){
        const target=this.buttons.get(Number(button.dataset.command));
        button.disabled=!target || target.state==="unavailable" || this.sending===true;
        if(button.dataset.speed) button.setAttribute("aria-pressed",String(Number(button.dataset.speed)===shown));
      }
    }
  }

  async press(button){
    const entity=this.buttons.get(Number(button.dataset.command));
    if (!entity || this.sending || (button.hasAttribute("data-confirm") && !confirm("Tắt quạt và đèn?"))) return;
    const notice=this.shadowRoot.querySelector(".notice");
    this.sending=true;
    this.renderStates();
    try{
      await this._hass.callService("button","press",{entity_id:entity.entity_id});
      notice.textContent="Đã gửi lệnh.";
    }catch(error){
      notice.textContent=error?.message || "Gửi lệnh thất bại.";
    }finally{
      this.sending=false;
      this.renderStates();
    }
  }
}
if (!customElements.get("vietphuong-fan-card")) customElements.define("vietphuong-fan-card",VietPhuongFanCard);
window.customCards=window.customCards||[];
if (!window.customCards.some(c=>c.type==="vietphuong-fan-card")) window.customCards.push({type:"vietphuong-fan-card",name:"Quạt thông minh Việt Phương",description:"Điều khiển hai quạt và hiển thị trạng thái RF"});
