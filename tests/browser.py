"""Optional Playwright integration test. Run from the release directory with both binaries present."""
from playwright.sync_api import sync_playwright
from pathlib import Path
import os,subprocess,json,tempfile,time
D=Path.cwd()
procs=[]
def start(name):
    p=subprocess.Popen([D/name]);procs.append(p);return p
try:
    with tempfile.TemporaryDirectory() as tmp,sync_playwright() as pw:
        viewer=start('TickScopeViewer')
        b=pw.chromium.launch(executable_path=os.getenv('CHROME'),args=['--no-sandbox','--disable-dev-shm-usage','--disable-gpu'])
        page=b.new_page(viewport={'width':1472,'height':1040})
        page.set_default_timeout(10000)
        errors=[]
        page.on("pageerror",lambda e: (errors.append(str(e)),print(e)))
        page.goto("http://127.0.0.1:9141")
        arena=start('TickScopeArenaProfile')
        def wait(expr):
            for _ in range(160):
                if page.evaluate(expr):return
                page.wait_for_timeout(75)
            raise RuntimeError(expr+" "+page.inner_text("header")+" "+page.inner_text("#notice"))
        wait("historyFrames.length>100 && boxes.length>10")
        print("Live",page.inner_text('#connection'),page.inner_text('#duration'))
        page.click('#burst')
        wait("historyFrames.some(f=>counters(f).Explosions>0)")
        page.click('#spike')
        wait("historyFrames.some(f=>f.us>20000)")
        time.sleep(1)
        if os.getenv('CAPTURE'):page.screenshot(path='/tmp/ts.png',full_page=True)
        page.click('#freeze')
        wait('snapshot && historyFrames.at(-1).tick>frame().tick+8')
        page.click('#zoom')
        wait('width>0')
        page.click('#compare')
        page.click('#prev')
        page.click('#next')
        page.click('#fit')
        captures=[]
        for button in ['#save','#trace']:
            with page.expect_download() as event:page.click(button)
            path=Path(tmp)/event.value.suggested_filename
            event.value.save_as(path)
            captures.append(path)
        assert len(json.loads(captures[1].read_text())['traceEvents'])>1000
        page.set_input_files('#load',captures[0])
        wait('offline && snapshot.length>100')
        page.click('#freeze')
        wait("!offline && online && historyFrames.length>0")
        print('Freeze, zoom, pin, native capture, reload and trace JSON OK')
        page.select_option('#mode','0')
        wait("info.status.mode===0")
        page.select_option('#mode','1')
        wait("frame().mode===1")
        page.select_option('#mode','2')
        wait("frame().mode===2")
        page.uncheck('#group1')
        wait("frame().mask===61")
        page.check('#group1')
        wait("frame().mask===63")
        page.check('#arm')
        page.click('#spike')
        wait("snapshot && frame().us>20000")
        print("Triggered",page.inner_text('#notice'))
        page.click('#freeze')
        arena.terminate();arena.wait(timeout=4)
        wait('!online')
        start('TickScopeArenaProfile')
        wait('online && session>=2 && historyFrames.length>2')
        assert not errors,errors
        print('Modes, category filters, trigger and reconnect OK')
        b.close()
finally:
    for p in procs:p.terminate()
    for p in procs:p.wait(timeout=4)
