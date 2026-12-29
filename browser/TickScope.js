/** Import object fragment for a profiled wasm32 module. Time is monotonic milliseconds. */
export const tickScopeImports = { now: () => performance.now() };

/**
 * Attach one synchronous consumer to the exports of a trusted single-thread module.
 * Publish the returned object as window.tickScope for a same-origin viewer.
 * Use mode and mask when opening each tick. No work runs on a background timer here.
 * @param {WebAssembly.Exports} wasm Module with memory, tsFront, tsPop and tsLost.
 * @returns {object} Recording controls and a bounded pull interface for the viewer.
 */
export function createTickScope(wasm) {
  const decoder = new TextDecoder();
  const labels = new Map();
  let tick = 0;
  let owner = null;
  const session = performance.timeOrigin;

  /** Copy one complete frame using the ABI checked in src/Wasm.cpp. */
  function copy(address) {
    // Reacquire both views after possible memory.grow between polls.
    const memory = wasm.memory.buffer;
    const bytes = new Uint8Array(memory);
    const view = new DataView(memory);
    const u32 = (p) => view.getUint32(p, true);
    const us = (p) => Number(view.getBigUint64(p, true)) / 1000;
    // Labels must be immutable for the module lifetime. Bound the lookup table.
    function label(p) {
      if (!p) return "";
      if (labels.has(p)) return labels.get(p);
      const end = bytes.subarray(p, p + 1024).indexOf(0);
      const name = decoder.decode(bytes.subarray(p, p + (end < 0 ? 1024 : end)));
      if (labels.size < 4096) labels.set(p, name);
      return name;
    }
    const lane = address + 64;
    const count = u32(lane + 4);
    const events = [];
    for (let i = 0, p = lane + 16; i < count; ++i, p += 40) {
      events.push([bytes[p + 38], label(u32(p)), us(p + 8), us(p + 16),
        view.getUint16(p + 36, true), u32(p + 32), Number(view.getBigInt64(p + 24, true))]);
    }
    tick = Number(view.getBigUint64(address, true));
    return { tick, start: us(address + 8), us: us(address + 16), mode: bytes[address + 36],
      mask: u32(address + 32), overflow: u32(lane + 8), lanes: count ? [[label(u32(lane)), events]] : [] };
  }

  return {
    mode: 2,
    mask: 0xffffffff,
    /** Claim the consumer for a newly opened inspector. */
    attach(id) {
      owner = id;
    },
    /** Apply only known capture controls at the next tick boundary. */
    command(id, key, value) {
      if (owner !== id) throw Error("Viewer replaced");
      if (key === "mode" && [0, 1, 2].includes(value)) this.mode = value;
      else if (key === "mask") this.mask = ((this.mask & ~63) | (value & 63)) >>> 0;
      else throw Error("Unknown control");
    },
    /** Drain completed frames without waiting for simulation or retaining borrowed bytes. */
    pull(id) {
      if (owner !== id) throw Error("Viewer replaced");
      const frames = [];
      for (let i = 0; i < 8; ++i) {
        const address = wasm.tsFront() >>> 0;
        if (!address) break;
        frames.push(copy(address));
        wasm.tsPop();
      }
      return { session, online: true, frames, cursor: tick, skipped: 0,
        info: { lost: Number(wasm.tsLost()), status: { tick, mode: this.mode, mask: this.mask } } };
    },
  };
}
