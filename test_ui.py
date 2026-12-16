import http.server, threading
server=http.server.ThreadingHTTPServer(("127.0.0.1",8765),http.server.SimpleHTTPRequestHandler)
threading.Thread(target=server.serve_forever,daemon=True).start()
from playwright.sync_api import sync_playwright
from pathlib import Path
with sync_playwright() as pw:
 b=pw.chromium.launch(executable_path='/usr/bin/google-chrome',args=['--no-sandbox'])
 for w in [360,390,768,1240]:
  p=b.new_page(viewport=dict(width=w,height=930))
  err=[]
  p.on('pageerror',lambda e:err.append(str(e)))
  p.goto('http://127.0.0.1:8765/web/')
  print(w,p.evaluate('document.documentElement.scrollWidth'),err)
  assert p.locator('#install').is_hidden()
  p.locator('#agree').check()
  assert p.locator('#install').is_visible()
  p.wait_for_function("!!customElements.get('esp-web-install-button')",timeout=8000)
  assert p.evaluate("document.documentElement.scrollWidth")<=w
  if w==360:p.screenshot(path='mobile.png')
  p.route("**/state",lambda route:route.fulfill(json=dict(listening=True,learning=-1,pending=-1,mask=1,names=['Phòng khách','Phòng ngủ'],notice='Sẵn sàng',ip='192.168.1.1',version='1.0')))
  p.goto('http://127.0.0.1:8765/device/main/')
  p.wait_for_timeout(350)
  print('device',p.evaluate('document.documentElement.scrollWidth'),err,p.locator('#info').inner_text())
  assert not err and p.locator('#t0').is_enabled() and p.locator('#t1').is_disabled()
  p.close()
