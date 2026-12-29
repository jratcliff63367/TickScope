/** @file
 * @brief Read-only wasm32 frame bridge for browser/TickScope.js.
 * @details Only the optional single-thread browser target compiles this file.
 * Layout assertions pin each byte offset used by the JavaScript reader.
 */
#include <tickscope/TickScope.h>
#include <stddef.h>

using namespace tickscope;
static_assert(kMaxThreads == 1 && kMaxEvents == 512);
static_assert(offsetof(Frame, tick) == 0 && offsetof(Frame, startNs) == 8 && offsetof(Frame, durationNs) == 16 &&
              offsetof(Frame, mask) == 32 && offsetof(Frame, mode) == 36 && offsetof(Frame, lanes) == 64);
static_assert(offsetof(Lane, name) == 0 && offsetof(Lane, count) == 4 && offsetof(Lane, lost) == 8 &&
              offsetof(Lane, events) == 16);
static_assert(sizeof(Event) == 40 && offsetof(Event, name) == 0 && offsetof(Event, startNs) == 8 &&
              offsetof(Event, durationNs) == 16 && offsetof(Event, value) == 24 && offsetof(Event, category) == 32 &&
              offsetof(Event, depth) == 36 && offsetof(Event, kind) == 38);

/// @return Oldest wasm32 frame address, borrowed until tsPop(), or zero if empty.
extern "C" const Frame* tsFront() noexcept
{
    return front();
}

/// Release the borrowed slot after synchronous copying. Only one consumer may drain the ring.
extern "C" void tsPop() noexcept
{
    pop();
}

/// @return Cumulative count of discarded ticks as a JavaScript BigInt.
extern "C" uint64_t tsLost() noexcept
{
    return droppedFrames();
}
