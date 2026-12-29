# Using and maintaining the TickScope SDK

[API declarations](../include/public/tickscope/) · [Implementation](../src/) · [Installed consumer tests](../tests/consumer/) · [Contributor rules](../AGENTS.md)

## Install into a disposable prefix

The Linux application tarball contains the test applications. Build the SDK from this checkout with CMake 3.16 or newer and a C++17 compiler.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel 4
(cd build && ctest --output-on-failure)
cmake --install build --prefix "$PWD/build/sdk"
cmake -S tests/consumer -B build/example -DSDK="$PWD/build/sdk"
cmake --build build/example
build/example/Disabled && build/example/Recorder && build/example/Adapter
```

In your own project configure CMAKE_PREFIX_PATH to point at that prefix, then select a target.

```cmake
find_package(TickScope CONFIG REQUIRED)
target_link_libraries(MyApplication PRIVATE TickScope::TickScope)
```

| Target | What the application gets |
|---|---|
| TickScope::Headers | Header-only instrumentation disabled by default. No recorder link dependency. |
| TickScope::TickScope | Native recorder and enabled macros. Supply a single consumer. |
| TickScope::TickStream | Linux TCP consumer, recorder and thread dependency. Keep the callback object alive until release returns. |

Include `<tickscope/TickScope.h>` or `<tickscope/TickStream.h>`. Earlier direct includes such as `"TickScope.h"` need the product prefix. With a source-only build use include/public as the search root. The original 0.1 enum values and constant spellings remain aliases. The streaming callback uses std::string across a C++ static library boundary. Build it and the application with compatible C++ runtimes. This library makes no cross-compiler plugin ABI guarantee.

## What crosses the boundary

The public event, lane and frame records are the read-only interface for a custom consumer. They describe observations, including which timestamps are relative, which fields are valid and how to distinguish overflow from loss of a whole frame. The producer ring, ownership indexes, thread-local registration, socket implementation, collector thread and generated viewer page stay private. Never include Local.h in a client.

1. Give each worker a unique slot and a permanent label. Recording stores pointers without copying strings.
2. The coordinator opens a frame before dispatch. Worker synchronization publishes the active frame to each writer. End every scope on its original thread and join workers before closing the frame.
3. A single consumer peeks at the oldest published frame. Finish reading or copy the valid entries before pop. Once popped, the producer can reuse that memory. Never combine a manual reader with a running stream.
4. If the consumer stalls, the producer rejects new frames once the ring is full. A lane that fills drops only that lane's subsequent observations. A disconnected Stream still drains the queue. These are three distinct loss mechanisms.

## Conventions and verification

The [Carbonite guide](https://docs.omniverse.nvidia.com/kit/docs/carbonite/215.0.1/CODING.html) separates product headers from implementation files. We use the explicit public and private directories requested for this repository. Previously CMake exported the entire include directory and the SDK had no installation test. Now an explicit allowlist installs only the recorder and, on Linux, the optional adapter. The consumer test checks the actual installed header list, configures an independent project and executes all three target variants.

Use the following commands from the repository root after configuring the build.

```bash
clang-format-18 --dry-run --Werror include/public/tickscope/*.h include/private/*.h src/*.cpp examples/*.cpp tests/*.cpp tests/consumer/*.cpp
doxygen docs/Doxyfile
doxygen docs/Internal.doxy
```

Open build/api/html/index.html for the SDK reference. Open build/internal-api/html/index.html for source browsing, private state, anonymous namespaces, the viewer, the synthetic workload and the tests. CI builds both and treats documentation warnings as failures. The [main guide](../README.md) covers runtime and browser testing.

## Freestanding WebAssembly client

[Build script](../scripts/wasm.sh) · [Synthetic tick](../examples/Browser.cpp) · [JavaScript adapter](../browser/TickScope.js) · [Demo host](../browser/index.html)

Build from the source tree with Zig 0.13.0 as the C++ compiler. The standalone source build is independent of the native CMake install. No standard C++ library, allocator, pthreads or TCP publisher is needed. The browser adapter is opt-in and targets one single-threaded wasm32 module per page.

1. Set `TICKSCOPE_WASM_SINGLE=1` consistently in every source of both targets. Include the usual public recorder header. Use slot zero. Keep labels in immutable, null-terminated UTF-8 storage for the module lifetime, at most 1024 bytes each. The adapter caches by address. Keep tick and sample values within JavaScript's safe integer range.
2. Baseline builds leave `TICKSCOPE_ENABLED` at zero. Omit the recorder, adapter, host controls and exports. For profiling define it as one and compile src/TickScope.cpp and src/Wasm.cpp. Export memory, tsFront, tsPop and tsLost. The bridge pins the layout at compile time. Ship the matching adapter with the binary.
3. Instantiate with the tickscope.now clock import. Pass mode and mask through your application's tick entry point. Changes apply at the next begin. The default viewer filters use the six low bits for Main, Physics, AI, Network, Queues and Memory. The remaining bits follow the host mask.
4. Serve the inspector and profile host at the same origin. Set the viewer URL fragment to #wasm. A child frame reads its parent. A separate browser window needs its opener. Only open trusted inspector code. The latest inspector takes the single reader slot. The session stays local and no captures are uploaded.

```js
import { createTickScope, tickScopeImports } from "./TickScope.js";
const { instance } = await WebAssembly.instantiate(bytes, { tickscope: tickScopeImports });
const recorder = window.tickScope = createTickScope(instance.exports);
// Once per simulation step in the demo
instance.exports.runTick(tick, recorder.mode, recorder.mask, 0);
```

The writer reserves records in the existing C++ ring. No serialization or label copying occurs in a scope. The only imported operation is the monotonic clock. Off skips clock reads and publication, but retains compiled checks and any active inspector polling. Statistics still timestamps samples. Detailed scopes use two clock reads per completed interval. Browser timer precision can collapse short scopes to zero. Measure a batch of operations when necessary. Times describe elapsed wall time, including interruptions, and do not measure GPU work.

The browser drains at most eight frames per poll, copying only populated events before pop. A ninth unconsumed tick drops without waiting. Each tick holds 512 records. Stalling the browser, detaching the inspector or opening an offline capture can fill the ring. Check Dropped frames and Tick overflow. A paused live view continues draining. Decoding, drawing and garbage collection can affect the client's frame cadence. Compare against the compiled-out build separately. The detached viewer still shares execution resources. Worker lanes, remote streaming and independent GPU timers remain outside this target.

### Reproduce browser checks

Run from the repository root with Python Playwright and Chromium installed. Set CHROME to a Chromium executable to override Playwright's default. The test starts a temporary loopback server.

```bash
bash scripts/wasm.sh
python3 tests/wasm.py
python3 scripts/standalone.py
```

The browser test checks actual imports, deterministic outputs, a controlled clock, filtering, dropped frames, memory growth, live controls, capture replay, trace export and inspector detach and return. To try the standalone file, open build/TickScope-Wasm.html in a browser. Its viewer stays embedded for local file compatibility.
