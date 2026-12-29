"""Exercise both freestanding binaries, the live inspector and capture replay on loopback."""

import json
import os
import threading
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from tempfile import TemporaryDirectory

from playwright.sync_api import sync_playwright


def verify(page):
    """Compare checksums and check the actual Wasm imports, event layout and ring limits."""
    return page.evaluate("""async () => {
        const { createTickScope } = await import('./TickScope.js');
        const load = async name => WebAssembly.compile(await (await fetch(name + '.wasm')).arrayBuffer());
        const [base, profile] = await Promise.all([load('baseline'), load('profile')]);
        const check = (v, msg) => { if (!v) throw Error(msg); };
        check(!WebAssembly.Module.imports(base).length, 'baseline import');
        const imports = WebAssembly.Module.imports(profile);
        check(imports.length === 1 && imports[0].module === 'tickscope' && imports[0].name === 'now', 'clock');
        const plain = (await WebAssembly.instantiate(base)).exports;
        check(!plain.tsFront, 'baseline recorder');
        let time = 0;
        const api = (await WebAssembly.instantiate(profile, {tickscope:{now:()=>++time}})).exports;
        const source = createTickScope(api);
        source.attach(1);
        for (let i = 1; i <= 20; ++i) {
            check(plain.runTick(i,0,0,0) === api.runTick(i,0,63,0), 'off checksum');
        }
        check(!time && !api.tsFront(), 'off read the clock or published');
        for (let i = 1; i <= 10; ++i)
            check(plain.runTick(i,0,0,1) === api.runTick(i,2,63,1), 'detail checksum');
        api.memory.grow(1);
        const { frames, info } = source.pull(1);
        check(frames.length === 8 && info.lost === 2 && !api.tsFront(), 'ring');
        const f = frames[0], e = f.lanes[0][1];
        check(f.tick === 1 && f.start === 1000 && f.us === 10000 && f.overflow === 0, 'frame units');
        check(e[0][1] === 'Client tick' && e[1][4] === 1 && e[1][5] === 2 && e[1][3] === 2000, 'scope');
        check(e[2][6] === 101 && e[5][0] === 2 && e[5][6] === 1, 'sample');
        api.runTick(11, 2, 2, 0);
        const filtered = source.pull(1).frames[0].lanes[0][1];
        check(filtered.length === 3 && filtered[0][4] === 0 && filtered[0][5] === 2, 'filter');
        return [plain.memory.buffer.byteLength, api.memory.buffer.byteLength - 65536];
    }""")


def exercise(url, tmp):
    """Drive real controls and ensure both embedded and detached viewers collect frames."""
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=os.getenv("CHROME"), args=["--no-sandbox", "--disable-dev-shm-usage"])
        page = browser.new_page(viewport={"width": 1500, "height": 1050})
        page.set_default_timeout(10000)
        errors = []
        page.on("pageerror", lambda e: errors.append(str(e)))
        page.goto(url)
        page.wait_for_function("!!window.tickScope && document.querySelector('iframe').contentDocument?.querySelector('#connection')")
        print("Initial memory (baseline, profile)", verify(page))
        view = page.frame(url=url + "viewer.html#wasm")
        view.wait_for_function("historyFrames.length >= 5 && boxes.length > 0")
        view.select_option("#mode", "1")
        view.wait_for_function("frame().mode === 1 && frame().lanes[0][1].every(e => e[0] === 1)")
        view.select_option("#mode", "0")
        view.wait_for_function("info.status.mode === 0 && online")
        view.select_option("#mode", "2")
        view.uncheck("#group1")
        view.wait_for_function("frame().mode === 2 && !(frame().mask & 2)")
        page.click("#burst")
        view.wait_for_function("historyFrames.some(f=>f.lanes[0][1].some(e=>e[0]===2))")
        view.click("#freeze")
        for button, name in [("save", "sample.ticks"), ("trace", "sample.json")]:
            with page.expect_download() as download:
                view.click("#" + button)
            download.value.save_as(tmp / name)
        assert json.loads((tmp / "sample.json").read_text())["traceEvents"]
        view.set_input_files("#load", tmp / "sample.ticks")
        view.wait_for_function("offline && snapshot.length > 0")
        view.click("#freeze")
        view.wait_for_function("online && !offline && historyFrames.length > 0")
        with page.expect_popup() as detached:
            page.click("#detach")
        popup = detached.value
        popup.wait_for_function("historyFrames.length > 1")
        popup.close()
        page.bring_to_front()
        page.wait_for_function("!document.querySelector('iframe').hidden && document.querySelector('iframe').contentDocument?.querySelector('#connection')?.classList.contains('live')")
        assert not errors, errors
        print("Wasm recorder, controls, live viewer, replay, trace and detached viewer OK")
        browser.close()


if __name__ == "__main__":
    folder = Path(__file__).resolve().parents[1] / "build/browser"
    handler = partial(SimpleHTTPRequestHandler, directory=str(folder))
    with ThreadingHTTPServer(("127.0.0.1", 0), handler) as server, TemporaryDirectory() as tmp:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        try:
            exercise(f"http://127.0.0.1:{server.server_port}/", Path(tmp))
        finally:
            server.shutdown()
