"""Bundle the synthetic Wasm client and inline inspector for a local file preview."""

import base64
from pathlib import Path

root = Path(__file__).resolve().parents[1] / "build/browser"
html = (root / "index.html").read_text()
adapter = (root / "TickScope.js").read_text().replace("export ", "")
viewer = (root / "viewer.html").read_bytes().replace(b'location.hash === "#wasm"', b"true")
module = (root / "profile.wasm").read_bytes()
html = html.replace('import { createTickScope, tickScopeImports } from "./TickScope.js";', adapter)
html = html.replace('await (await fetch("./profile.wasm")).arrayBuffer()',
                    f'Uint8Array.from(atob("{base64.b64encode(module).decode()}"), c => c.charCodeAt(0))')
html = html.replace('inspector.src = url;', 'inspector.srcdoc = new TextDecoder().decode('
                    f'Uint8Array.from(atob("{base64.b64encode(viewer).decode()}"), c => c.charCodeAt(0)));', 1)
# An embedded document inherits the parent origin, even under file://.
# Opening a separate file does not reliably share this origin.
html = html.replace('id="detach" disabled', 'id="detach" hidden disabled')
(root.parent / "TickScope-Wasm.html").write_text(html)
