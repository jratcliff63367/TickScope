# TickScope

[Public SDK](include/public/tickscope/) · [Private headers](include/private/) · [Implementation](src/) · [CMake integration and documentation](docs/SDK.md)

## Try the WebAssembly client

Build with Zig 0.13.0 (or the equivalent Python ziglang package) and Python 3.

```bash
bash scripts/wasm.sh
python3 scripts/standalone.py
python3 -m http.server 9142 --bind 127.0.0.1 --directory build/browser
```

Open [the browser demo](http://127.0.0.1:9142/). Inject a CPU burst, select its marker and inspect the nested work. Switch among Off, Statistics and Detailed scopes. Separate viewer opens a second window. The inspector reads local WebAssembly memory through a same-origin adapter. No native telemetry service runs. For an offline embedded viewer, open build/TickScope-Wasm.html directly.

[Integrate a single-threaded Wasm client](docs/SDK.md#freestanding-webassembly-client) with the same C++ instrumentation macros and capture format. The Linux package below remains a separate native example.

Inspect live C++ frame timings, counters and events in a browser. The Linux kit runs on x86-64 Ubuntu and WSL2. All binaries are static. The viewer embeds its HTML, JavaScript and styles and works offline.

## Run the release

Download the [Linux package](https://github.com/jratcliff63367/TickScope/releases/tag/v0.1.0) or paste this into Ubuntu. Use a fresh directory.

```bash
mkdir -p ~/TickScope-0.1.0 && cd ~/TickScope-0.1.0 &&
base=https://github.com/jratcliff63367/TickScope/releases/download/v0.1.0 &&
file=TickScope-0.1.0-linux-x86_64.tar.gz &&
curl -fLO "$base/$file" && curl -fLO "$base/$file.sha256" &&
sha256sum -c "$file.sha256" && tar xzf "$file" --strip-components=1 &&
bash start.sh
```

Visit [localhost:9141](http://localhost:9141). The script starts the instrumented workload and viewer. Ctrl+C ends both. Next time use `cd ~/TickScope-0.1.0 && bash start.sh`.

| Binary | Purpose |
|---|---|
| TickScopeArena | Baseline with instrumentation compiled out. No socket. |
| TickScopeArenaProfile | Same workload with a recorder and loopback TCP publisher on 9140. |
| TickScopeViewer | Connects to the publisher, retains recent history and serves the web UI on 9141. Automatically reconnects. |
| TickScopeTests | Standalone recorder correctness and concurrency tests. |
| TickScopeBench | Local median cost per operation. Compare against the empty loop on your hardware. |

To keep the viewer open while restarting the profiled process, run each in its own terminal. For a second pair use `./TickScopeArenaProfile --port 9240` and `./TickScopeViewer --connect 9240 --port 9241`. The launcher accepts TS_SOURCE_PORT and TS_VIEWER_PORT. Bindings are IPv4 loopback only. Use a trusted machine. There is no authentication or encryption. Do not expose or forward these ports. One viewer process connects to each source. Browser tabs share its controls.

## A two-minute inspection

1. Select **Queue depth** next to Tick history. Lower the queue budget to 8. Trigger a cascade. One synthetic event generates three more per generation, up to 364 work items in an isolated cascade. Watch deferred work drain over successive ticks. Select a marker to inspect its tick.
2. Resume live. Raise **Lock hold** to 1,000 microseconds. Compare the mutex waits on the worker lanes. Raise allocations to exercise actual allocator calls. The byte counter reports requested allocations per tick, not resident memory.
3. Reset lock hold. Arm the capture trigger at 20 ms and inject a 23 ms spike. The viewer freezes the first tick exceeding the threshold, including preceding history. The source and background collection continue. A slow machine may trigger earlier.
4. Use the wheel to zoom, drag to pan, double-click a span to isolate it, and use Fit to reset. Pin a baseline and choose another tick. Delta compares inclusive time by thread and full scope path. Self time excludes timed child scopes. Waiting contributes to elapsed time. Process CPU measures CPU microseconds across the process during the tick, so it can exceed wall time.
5. Save the rolling history as a .ticks file and reopen it with Open capture. The selected tick is retained. The native viewer may run alone for offline inspection. Export Perfetto writes Chrome trace-event JSON for [Perfetto](https://ui.perfetto.dev/). Open exported JSON there, and use .ticks in TickScope itself. Treat captures as diagnostic data.
6. Switch to Statistics for counters and markers only. Off disables recording but keeps the control connection alive. Pause view freezes the browser only. Orange marks flag ticks over the harness's 16.67 ms target. The purple counter uses its own scale. Hover for exact values.

The overview and p99 reflect the selected history window, up to 1,800 ticks. At 60 Hz that is about 30 seconds. The server also caps retained frame data at 64 MiB. Save before closing the viewer or restarting the source. Reconnection starts a new live history. The capture trigger requires a connected, actively polling browser.

## Synthetic workload

The target is 60 ticks per second. All game terms are labels for CPU budgets or generated counts. There is no physics, navigation, renderer, game network or character simulation. Five persistent workers receive synchronized jobs. One to three burn CPU for the mock physics workload. Two handle simulated planning and encoding. Contention, CPU consumption, allocations, queued work and the thread synchronization are real. The telemetry stream uses its own thread. The workload is intentionally synthetic and does not predict a game's capacity.

Run the two builds with identical settings to check their final work checksums. Stop the default profiled source first or choose another port.

```bash
./TickScopeTests
./TickScopeBench
./TickScopeArena --ticks 120 --players 8 --burst 1
./TickScopeArenaProfile --ticks 120 --players 8 --burst 1 --port 9240
```

The checksum covers synthetic work counts. It is independent of scheduling and timing. It does not establish that every program state is identical.

## Integrate the recorder

Link the CMake TickScope target to enable recording. For an uninstrumented target, link TickScope::Headers or add only include/public to your search path. TICKSCOPE_ENABLED defaults to zero. All TS macros then discard their arguments. Keep instrumentation expressions free of side effects.

```cpp
#include <tickscope/TickScope.h>

void update(unsigned long long tick, int bullets)
{
    TS_BEGIN(tick, tickscope::Mode::eDetail, 0x3);
    {
        TS_SCOPE(1, "Tick");
        TS_COUNTER("Active bullets", bullets);
        {
            TS_SCOPE(2, "Batch");
            // Existing work goes here.
        }
        if (bullets > 500) TS_MARK("Heavy batch", bullets);
    }
    TS_END();
}
```

Call `TS_THREAD(0, "Main")` once on the coordinator and assign one unique slot to each recording worker before use. Use static string literals. The sample above assumes a registered main thread and a consumer. Use one category bit per timed region. Statistics and markers use signed 64-bit values. Keep values within the JavaScript safe integer range for exact display.

- **Frame boundary.** There is one process-wide recorder and one coordinator. Begin before dispatch, establish a synchronization barrier, join all participating work, then end. All scopes must end on their originating thread within the tick. Recording outside this interval or across independent, unsynchronized loops is unsupported. Never change the mode midway through a frame.
- **Storage.** The recorder uses 64 preallocated frame slots, 16 fixed writer lanes per frame and 512 events per lane. It records names by reference. No heap allocation, socket I/O or blocking mutex occurs on the recording path. Excess events increment the frame overflow count. A stalled consumer causes new frames to be dropped rather than overwriting borrowed storage.
- **Consumer.** One reader calls tickscope::front() and tickscope::pop(). Consume each borrowed frame before popping. Alternatively use TickStream and create a Stream with a Transport implementation as in examples/Arena.cpp. The transport owns the consumer until release(). Keep callbacks alive until release returns. Stop producers before shutdown. The streaming adapter discards frames while disconnected.
- **Protocol.** The Linux adapter batches records by tick and sends newline-delimited JSON over TCP. The viewer posts controls to the loopback HTTP bridge and polls for batches by sequence. Commands are a name and integer on one line. Counters and scope names come from the source. Workload controls and category names in this release are specific to the sample. The protocol is experimental. Labels are ASCII, capped at 96 bytes. The wire format uses microseconds and the recorder uses nanoseconds.

## Build and test

Use CMake 3.16+, a C++17 compiler, make and Linux development libraries. Ubuntu users can install them with `sudo apt install build-essential cmake python3`.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
(cd build && ctest --output-on-failure)
bash package.sh
```

Run `python3 /path/to/tests/integration.py` from the extracted release directory. Optional browser coverage uses Playwright Python with Chromium. From the build directory run `python3 ../tests/browser.py`. Set CHROME to override the browser binary. Release packaging needs neither Node nor Python. The core library has no viewer dependency. Only the Linux x86-64 build has been tested. A WebAssembly transport and in-game integration are outside this release.
