import http.server, threading, json
server=http.server.ThreadingHTTPServer(("127.0.0.1",8765),http.server.SimpleHTTPRequestHandler)
threading.Thread(target=server.serve_forever,daemon=True).start()
from playwright.sync_api import sync_playwright

base_state = dict(
    fan1_speed=-1, fan1_light=-1, fan1_source='unknown', fan1_requested_speed=-1,
    fan2_speed=-1, fan2_light=-1, fan2_source='unknown', fan2_requested_speed=-1,
    listening=True, names=['Quạt 1', 'Quạt 2'], mask=0, learning=-1, pending=-1,
    sw_mask=0, sw_count=8, sw_learning=-1, sw_pending=-1,
    ir_mask=0, ir_count=32, ir_learning=-1, ir_pending=-1, ir_ready=True,
    ir_names=[''] * 32, devices=[], notice='Chọn nút để bắt đầu học.',
    ip='192.168.1.1', version='1.0-test',
)

import os
CHROME=next((p for p in ['/usr/bin/google-chrome','/usr/bin/google-chrome-stable','/usr/sbin/google-chrome-stable','/usr/bin/chromium'] if os.path.exists(p)),None)
def sidebar_hidden(p):
 p.wait_for_function("getComputedStyle(document.getElementById('sidebar')).visibility==='hidden'")
 assert p.locator('#sidebar').is_hidden()

with sync_playwright() as pw:
 b=pw.chromium.launch(**({'executable_path':CHROME} if CHROME else {}),args=['--no-sandbox'])
 for w in [360,390,768,1240]:
  p=b.new_page(viewport=dict(width=w,height=930))
  err=[]
  p.on('pageerror',lambda e:err.append(str(e)))
  p.route('**/tools/install-button.js',lambda route:route.fulfill(content_type='application/javascript',body="customElements.define('esp-web-install-button',class extends HTMLElement{})"))
  p.goto('http://127.0.0.1:8765/web/')
  print('installer',w,p.evaluate('document.documentElement.scrollWidth'),err)
  assert p.locator('#install').is_hidden()
  p.locator('#agree').check()
  assert p.locator('#install').is_visible()
  p.wait_for_function("!!customElements.get('esp-web-install-button')",timeout=8000)
  assert p.evaluate("document.documentElement.scrollWidth")<=w
  if w==360:p.screenshot(path='mobile.png')
  p.close()

 p=b.new_page(viewport=dict(width=390,height=930))
 err=[]
 p.on('pageerror',lambda e:err.append(str(e)))
 state=json.loads(json.dumps(base_state))
 def state_route(route):
  route.fulfill(json=state)
 def action_route(route):
  body=route.request.post_data or ''
  if body.startswith('adddev:'):
   _,dtype,name=body.split(':',2)
   dev_id=len(state['devices'])+1
   dev=dict(id=dev_id,name=name,type=dtype,fan=0 if dtype=='fan' else 0,buttons=[])
   state['devices'].append(dev)
   state['notice']='Đã thêm thiết bị.'
   if dtype=='fan':
    state['names'][0]=name
  elif body.startswith('addbtnfan:'):
   _,dev_id,role,name=body.split(':',3)
   dev=next(d for d in state['devices'] if d['id']==int(dev_id))
   dev['buttons'].append(dict(id=len(dev['buttons'])+1,name=name,slot=int(role),role=int(role),learned=False))
   state['notice']='Đã thêm nút.'
  elif body.startswith('namebtn:'):
   _,btn_id,name=body.split(':',2)
   for d in state['devices']:
    for b in d['buttons']:
     if b['id']==int(btn_id): b['name']=name
   state['notice']='Đã đổi tên nút.'
  elif body.startswith('name'):
   state['notice']='Đã đổi tên.'
  else:
   state['notice']='Đã nhận yêu cầu'
  route.fulfill(status=200,body='OK')
 p.route('**/state',state_route)
 p.route('**/action',action_route)
 p.goto('http://127.0.0.1:8765/device/main/')
 p.wait_for_selector('#empty:not([hidden])')
 assert err==[]
 assert p.evaluate('document.documentElement.scrollWidth')<=390
 assert p.locator('#tab-devices').is_visible()
 p.locator('#add-device').click()
 p.locator('#dev-type').select_option('fan')
 p.locator('#dev-name').fill('Phòng khách')
 p.locator('#add-device-form button[type=submit]').click()
 p.wait_for_selector('.device')
 assert 'Phòng khách' in p.locator('.device h2').inner_text()
 p.locator('[data-action="open-add-button"]').click()
 p.locator('form[data-form="add-button"] button[type=submit]').click()
 p.wait_for_selector('.btn-row')
 assert p.locator('.btn-name').inner_text()=='Tắt quạt'
 assert 'Chưa học' in p.locator('[data-badge]').inner_text()
 p.on('dialog', lambda d: d.accept('Tắt nhanh'))
 p.locator('[data-action="rename-btn"]').click()
 p.wait_for_function("document.querySelector('.btn-name')?.textContent === 'Tắt nhanh'")
 sidebar_hidden(p)
 p.locator('#menu-toggle').click()
 p.wait_for_function("getComputedStyle(document.getElementById('sidebar')).visibility==='visible'")
 assert p.locator('#sidebar').is_visible()
 assert 'Phòng khách' in p.locator('#tree-devices').inner_text()
 assert 'Tắt nhanh' in p.locator('#tree-devices').inner_text()
 p.locator('#sidebar [data-nav="button"]').click()
 p.wait_for_selector('.btn-row.flash')
 sidebar_hidden(p)
 p.locator('#menu-toggle').click()
 p.locator('#sidebar [data-nav="settings"][data-section="status"]').click()
 assert p.locator('#tab-settings').is_visible()
 assert p.locator('#st-version').inner_text()=='1.0-test'
 sidebar_hidden(p)
 # Dark mode toggle persists across reload.
 p.locator('#theme-toggle').click()
 assert p.evaluate("document.documentElement.dataset.theme")=='dark'
 p.reload()
 p.wait_for_selector('.device')
 p.wait_for_function("document.getElementById('head-status').textContent !== 'Đang kiểm tra…'")
 assert p.evaluate("document.documentElement.dataset.theme")=='dark'
 assert err==[]
 assert p.evaluate('document.documentElement.scrollWidth')<=390
 p.locator('#menu-toggle').click()
 p.locator('#sidebar [data-toggle-device]').click()
 assert p.locator('#sidebar .tree-branch').first.evaluate("el=>!el.classList.contains('open')")
 p.locator('#sidebar [data-toggle-device]').click()
 assert p.locator('#sidebar .tree-branch').first.evaluate("el=>el.classList.contains('open')")
 p.locator('#sidebar [data-nav="settings"][data-section="wifi"]').click()
 assert p.locator('#settings-wifi').evaluate("el=>el.open && !el.closest('#tab-settings').hidden")
 p.screenshot(path='device-ui-dark.png',full_page=True)
 p.locator('#theme-toggle').click()
 assert p.evaluate("document.documentElement.dataset.theme")=='light'
 p.screenshot(path='device-ui.png',full_page=True)
 print('device ui ok',err)
 p.close()

 # Desktop layout shows persistent sidebar, no hamburger.
 p=b.new_page(viewport=dict(width=1240,height=930))
 err=[]
 p.on('pageerror',lambda e:err.append(str(e)))
 p.route('**/state',lambda route:route.fulfill(json=base_state))
 p.goto('http://127.0.0.1:8765/device/main/')
 p.wait_for_selector('#empty:not([hidden])')
 assert p.locator('#sidebar').is_visible()
 assert p.locator('#menu-toggle').is_hidden()
 assert p.evaluate('document.documentElement.scrollWidth')<=1240
 p.locator('#sidebar [data-nav="settings"][data-section="ota"]').click()
 assert p.locator('#settings-ota').evaluate("el=>el.open")
 p.locator('#sidebar [data-nav="devices"]').click()
 assert p.locator('#tab-devices').is_visible()
 assert not err
 p.close()

 # Empty layout still renders cleanly on all widths.
 for w in [360,390,768,1240]:
  p=b.new_page(viewport=dict(width=w,height=930))
  err=[]
  p.on('pageerror',lambda e:err.append(str(e)))
  p.route('**/state',lambda route:route.fulfill(json=base_state))
  p.goto('http://127.0.0.1:8765/device/main/')
  p.wait_for_selector('#empty:not([hidden])')
  assert p.evaluate('document.documentElement.scrollWidth')<=w
  assert err==[]
  p.close()
 b.close()
print('UI_OK')
