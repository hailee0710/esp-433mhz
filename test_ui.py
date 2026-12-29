import http.server, threading, json, os
server=http.server.ThreadingHTTPServer(("127.0.0.1",8765),http.server.SimpleHTTPRequestHandler)
threading.Thread(target=server.serve_forever,daemon=True).start()
from playwright.sync_api import sync_playwright

base_state = dict(
    listening=True, ir_ready=True, learning=-1, pending=-1,
    tx_hold_btn=0, tx_hold_ms=0, devices=[],
    notice='Chọn nút để bắt đầu học.', ip='192.168.1.1', wifi='Hailee', version='1.0-test',
)

def sidebar_hidden(p):
 p.wait_for_function("getComputedStyle(document.getElementById('sidebar')).visibility==='hidden'")
 assert p.locator('#sidebar').is_hidden()

CHROME=next((p for p in ['/usr/bin/google-chrome','/usr/bin/google-chrome-stable','/usr/sbin/google-chrome-stable','/usr/bin/chromium'] if os.path.exists(p)),None)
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
 next_btn=[1]
 requests=[]
 def state_route(route):
  route.fulfill(json=state)
 def action_route(route):
  body=route.request.post_data or ''
  requests.append(body)
  if body.startswith('adddev:'):
   _,dtype,name=body.split(':',2)
   dev_id=len(state['devices'])+1
   state['devices'].append(dict(id=dev_id,name=name,type=dtype,buttons=[]))
   state['notice']='Đã thêm thiết bị.'
  elif body.startswith('addbtn:'):
   _,dev_id,hold,name=body.split(':',3)
   dev=next(d for d in state['devices'] if d['id']==int(dev_id))
   bid=next_btn[0]; next_btn[0]+=1
   dev['buttons'].append(dict(id=bid,name=name,kind='none',learned=False,hold_ms=int(hold)))
   state['notice']='Đã thêm nút.'
  elif body.startswith('namebtn:'):
   _,btn_id,name=body.split(':',2)
   for d in state['devices']:
    for b in d['buttons']:
     if b['id']==int(btn_id): b['name']=name
   state['notice']='Đã đổi tên nút.'
  elif body.startswith('holdbtn:'):
   _,btn_id,ms=body.split(':',2)
   for d in state['devices']:
    for b in d['buttons']:
     if b['id']==int(btn_id): b['hold_ms']=int(ms)
   state['notice']='Đã cập nhật thời gian giữ.'
  elif body.startswith('learnbtn:'):
   _,btn_id=body.split(':',1)
   state['learning']=int(btn_id); state['pending']=-1
   state['notice']='Bấm nút trên remote 433 MHz trong 15 giây.'
  elif body.startswith('txbtn:'):
   _,btn_id=body.split(':',1)
   btn=None
   for d in state['devices']:
    for b in d['buttons']:
     if b['id']==int(btn_id): btn=b
   if btn and btn['hold_ms']>0:
    state['tx_hold_btn']=int(btn_id); state['tx_hold_ms']=btn['hold_ms']
    state['notice']='Đang phát lệnh giữ…'
   else:
    state['notice']='Đã phát RF · chưa xác nhận'
  elif body=='cancel':
   state['learning']=-1;state['pending']=-1;state['notice']='Đã hủy.'
  elif body=='save':
   if state['pending']>=0:
    bid=state['pending']
    for d in state['devices']:
     for b in d['buttons']:
      if b['id']==bid:
       b['learned']=True
       b['kind']='ir' if d['type']=='ir' else 'raw32'
    state['pending']=-1;state['learning']=-1
    state['notice']='Đã lưu mã học trên ESP.'
  elif body.startswith('del'):
   state['notice']='Đã xóa.'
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
 sidebar_hidden(p)
 # Tạo thiết bị RF.
 p.locator('#add-device').click()
 assert p.locator('#dev-type option[value="rf"]').count()==1
 assert p.locator('#dev-type option[value="ir"]').count()==1
 p.locator('#dev-type').select_option('rf')
 p.locator('#dev-name').fill('Đèn khách')
 p.locator('#add-device-form button[type=submit]').click()
 p.wait_for_selector('.device')
 assert 'Đèn khách' in p.locator('.device h2').inner_text()
 assert 'RF 433 MHz' in p.locator('.device .chip').first.inner_text()
 # Thêm nút thường.
 p.locator('[data-action="open-add-button"]').click()
 form=p.locator('form[data-form="add-button"]')
 assert 'Giữ (ms)' in form.locator('.hold-field').inner_text()
 form.locator('input[name="name"]').fill('Bật')
 form.locator('input[name="hold"]').fill('0')
 form.locator('button[type=submit]').click()
 p.wait_for_selector('.btn-row')
 assert p.locator('.btn-name').inner_text()=='Bật'
 assert 'Chưa học' in p.locator('[data-kind]').inner_text()
 # Thêm nút giữ 3 giây.
 p.locator('[data-action="open-add-button"]').click()
 form=p.locator('form[data-form="add-button"]')
 form.locator('input[name="name"]').fill('Đảo chiều')
 form.locator('input[name="hold"]').fill('3000')
 form.locator('button[type=submit]').click()
 p.wait_for_function("document.querySelectorAll('.btn-row').length===2")
 hold_row=p.locator('.btn-row',has_text='Đảo chiều')
 assert 'Giữ 3s' in hold_row.locator('.badge.hold').inner_text()
 assert 'Gửi 3s' in hold_row.locator('[data-action="send"]').inner_text()
 # Đổi tên nút.
 p.on('dialog',lambda d:d.accept('Bật nhanh'))
 p.locator('.btn-row').first.locator('[data-action="rename-btn"]').click()
 p.wait_for_function("document.querySelector('.btn-name')?.textContent === 'Bật nhanh'")
 # Học thử -> đang học -> hủy.
 first_row=p.locator('.btn-row').first
 first_row.locator('[data-action="learn"]').click()
 p.wait_for_function("document.querySelector('.btn-row [data-badge]')?.textContent === 'Đang học'")
 assert requests[-1].startswith('learnbtn:')
 p.locator('#cancel').click()
 p.wait_for_function("document.getElementById('cancel').hidden")
 # Giả lập nhận khung -> chờ lưu -> lưu.
 state['learning']=-1;state['pending']=1;state['notice']='Đã nhận hai khung khớp. Bấm Lưu nếu đúng nút.'
 p.wait_for_selector('#save:not([hidden])',timeout=5000)
 p.locator('#save').click()
 p.wait_for_function("document.querySelector('.btn-row [data-kind]')?.textContent === 'RAW32'")
 assert 'Đã học' in p.locator('.btn-row').first.locator('[data-badge]').inner_text()
 # Học nốt nút giữ 3 giây.
 state['learning']=-1;state['pending']=2;state['notice']='Đã nhận hai khung khớp. Bấm Lưu nếu đúng nút.'
 p.wait_for_selector('#save:not([hidden])',timeout=5000)
 p.locator('#save').click()
 p.wait_for_function("document.querySelectorAll('.btn-row [data-kind]')[1]?.textContent === 'RAW32'")
 # Gửi nút giữ 3s -> thấy trạng thái đang phát -> kết thúc.
 hold_row=p.locator('.btn-row',has_text='Đảo chiều')
 hold_row.locator('[data-action="send"]').click()
 p.wait_for_function("document.querySelector('.btn-row:last-child [data-badge]')?.textContent.startsWith('Đang phát')")
 assert requests[-1]=='txbtn:2'
 assert p.locator('#theme-toggle').is_enabled()
 state['tx_hold_btn']=0;state['tx_hold_ms']=0;state['notice']='Đã phát lệnh.'
 p.wait_for_function("document.querySelector('.btn-row:last-child [data-badge]')?.textContent === 'Đã học'",timeout=5000)
 # Flow IR đầy đủ: tạo thiết bị IR, thêm nút giữ 1s, học, lưu, gửi.
 p.locator('#add-device').click()
 p.locator('#dev-type').select_option('ir')
 p.locator('#dev-name').fill('Điều hòa')
 p.locator('#add-device-form button[type=submit]').click()
 p.wait_for_function("document.querySelectorAll('.device').length===2")
 ir_card=p.locator('.device',has_text='Điều hòa')
 assert 'Hồng ngoại' in ir_card.locator('.chip').first.inner_text()
 ir_card.locator('[data-action="open-add-button"]').click()
 ir_form=ir_card.locator('form[data-form="add-button"]')
 ir_form.locator('input[name="name"]').fill('Mát')
 ir_form.locator('input[name="hold"]').fill('1000')
 ir_form.locator('button[type=submit]').click()
 p.wait_for_function("document.querySelectorAll('.device')[1]?.querySelectorAll('.btn-row').length===1")
 ir_row=ir_card.locator('.btn-row')
 assert 'Giữ 1s' in ir_row.locator('.badge.hold').inner_text()
 ir_row.locator('[data-action="learn"]').click()
 p.wait_for_function("document.querySelectorAll('.device')[1]?.querySelector('[data-badge]')?.textContent === 'Đang học'")
 assert requests[-1]=='learnbtn:3'
 state['learning']=-1;state['pending']=3;state['notice']='Đã nhận tín hiệu IR. Bấm Lưu nếu đúng lệnh.'
 p.wait_for_selector('#save:not([hidden])',timeout=5000)
 p.locator('#save').click()
 p.wait_for_function("document.querySelectorAll('.device')[1]?.querySelector('[data-kind]')?.textContent === 'IR'")
 ir_row.locator('[data-action="send"]').click()
 p.wait_for_function("document.querySelectorAll('.device')[1]?.querySelector('[data-badge]')?.textContent.startsWith('Đang phát')")
 assert requests[-1]=='txbtn:3'
 state['tx_hold_btn']=0;state['tx_hold_ms']=0;state['notice']='Đã phát lệnh.'
 p.wait_for_function("document.querySelectorAll('.device')[1]?.querySelector('[data-badge]')?.textContent === 'Đã học'",timeout=5000)
 # Sidebar cây, mobile drawer.
 assert p.locator('#sidebar').is_hidden()
 p.locator('#menu-toggle').click()
 p.wait_for_function("getComputedStyle(document.getElementById('sidebar')).visibility==='visible'")
 assert p.locator('#sidebar').is_visible()
 assert 'Đèn khách' in p.locator('#tree-devices').inner_text()
 assert 'Bật nhanh' in p.locator('#tree-devices').inner_text()
 assert 'Đảo chiều' in p.locator('#tree-devices').inner_text()
 assert 'Điều hòa' in p.locator('#tree-devices').inner_text()
 assert 'Mát' in p.locator('#tree-devices').inner_text()
 p.locator('#sidebar [data-nav="button"]').first.click()
 p.wait_for_selector('.btn-row.flash')
 sidebar_hidden(p)
 p.locator('#menu-toggle').click()
 p.locator('#sidebar [data-nav="settings"][data-section="status"]').click()
 assert p.locator('#tab-settings').is_visible()
 assert p.locator('#st-version').inner_text()=='1.0-test'
 assert p.locator('#st-wifi').inner_text()=='Hailee'
 assert p.locator('#st-ip').inner_text()=='192.168.1.1'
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
 p.locator('#sidebar [data-toggle-device]').first.click()
 assert p.locator('#sidebar .tree-branch').first.evaluate("el=>!el.classList.contains('open')")
 p.locator('#sidebar [data-toggle-device]').first.click()
 assert p.locator('#sidebar .tree-branch').first.evaluate("el=>el.classList.contains('open')")
 p.locator('#sidebar [data-nav="settings"][data-section="wifi"]').click()
 assert p.locator('#settings-wifi').evaluate("el=>el.open && !el.closest('#tab-settings').hidden")
 p.screenshot(path='device-ui-dark.png',full_page=True)
 assert p.evaluate("getComputedStyle(document.body).backgroundColor")=='rgb(10, 10, 10)'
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
 b.close()
print('UI_OK')
