/** @file
 * @brief Single-producer frame publication with one lane per synchronized writer.
 */

#include <tickscope/TickScope.h>
#if defined(TICKSCOPE_WASM_SINGLE)
/// Browser monotonic milliseconds. This import must never reenter the module.
extern "C" __attribute__((import_module("tickscope"), import_name("now"))) double tsNow() noexcept;
/// Freestanding builds have no assertion runtime.
#define TS_CHECK(condition)                                                                                            \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(condition))                                                                                              \
            __builtin_trap();                                                                                          \
    } while (false)
#else
#include <atomic>
#include <cassert>
#include <chrono>
/// Check recorder invariants in native debug builds.
#define TS_CHECK(condition) assert(condition)
#endif

namespace tickscope
{
namespace
{
Frame g_frames[kHistory]; ///< Preallocated ring. A slot cannot be reused until the consumer releases it.
#if defined(TICKSCOPE_WASM_SINGLE)
using Index = uint64_t; ///< Only one execution thread accesses this ring.
/// The browser has one writer and no TLS runtime.
#define TS_LOCAL
#else
using Index = std::atomic<uint64_t>; ///< Native producer and consumer run independently.
/// Independent registration state per native writer.
#define TS_LOCAL thread_local
#endif
alignas(64) Index g_head{0}; ///< Completed frames visible to the consumer.
alignas(64) Index g_tail{0}; ///< Frames returned to the producer.
Index g_dropped{0};          ///< Whole ticks rejected by a full ring.

/// @param index Published sequence owned by the other side of the ring.
/// @return Sequence after acquiring any preceding writes.
uint64_t acquire(const Index& index) noexcept
{
#if defined(TICKSCOPE_WASM_SINGLE)
    return index;
#else
    return index.load(std::memory_order_acquire);
#endif
}

/// @param index Sequence owned by this caller or an independent loss counter.
/// @return Snapshot without imposing cross-thread ordering.
uint64_t readLocal(const Index& index) noexcept
{
#if defined(TICKSCOPE_WASM_SINGLE)
    return index;
#else
    return index.load(std::memory_order_relaxed);
#endif
}

/// @param index Producer or consumer sequence to advance after finishing slot access.
void publish(Index& index) noexcept
{
#if defined(TICKSCOPE_WASM_SINGLE)
    ++index;
#else
    index.fetch_add(1, std::memory_order_release);
#endif
}

Frame* g_current = nullptr; ///< Coordinator publishes this pointer to workers through the caller’s dispatch barrier.
TS_LOCAL unsigned g_slot = kMaxThreads; ///< Unregistered sentinel until this writer claims a lane.
TS_LOCAL const char* g_label = nullptr; ///< Borrowed name for subsequent writes on this thread.
TS_LOCAL uint16_t g_depth = 0;          ///< Number of successfully reserved open scopes on this thread.

/**
 * @brief Read the recorder clock.
 *
 * @return Monotonic nanoseconds. The epoch is process platform dependent.
 */
uint64_t now() noexcept
{
#if defined(TICKSCOPE_WASM_SINGLE)
    return static_cast<uint64_t>(tsNow() * 1000000.0);
#else
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
#endif
}

/**
 * @brief Reserve an observation without blocking the writer.
 *
 * @param kind Time interval, counter or marker.
 * @param name Borrowed immutable label.
 * @param category Selection bits or zero for instantaneous values.
 * @param number Signed payload or zero for a scope.
 * @return Borrowed writable event, or null if unregistered or full.
 * @pre A recording frame is active.
 */
Event* append(Kind kind, const char* name, uint32_t category, int64_t number) noexcept
{
    if (g_slot >= kMaxThreads)
        return nullptr;
    Lane& lane = g_current->lanes[g_slot];
    if (lane.count == kMaxEvents)
    {
        ++lane.lost;
        return nullptr;
    }
    lane.name = g_label;
    auto& e = lane.events[lane.count++];
    e = {name, now() - g_current->startNs, 0, number, category, g_depth, kind};
    return &e;
}
} // namespace

void thread(unsigned slot, const char* name) noexcept
{
    TS_CHECK(g_depth == 0 && slot < kMaxThreads);
    g_slot = slot;
    g_label = name;
}

void begin(uint64_t tick, Mode mode, uint32_t mask) noexcept
{
    TS_CHECK(!g_current);
    if (mode == Mode::eOff)
        return;
    auto h = readLocal(g_head);
    if (h - acquire(g_tail) >= kHistory)
    {
        ++g_dropped;
        return;
    }
    g_current = &g_frames[h % kHistory];
    g_current->tick = tick;
    g_current->mode = mode;
    g_current->mask = mode == Mode::eDetail ? mask : 0;
    g_current->dropped = readLocal(g_dropped);
    for (auto& lane : g_current->lanes)
    {
        lane.count = 0;
        lane.lost = 0;
    }
    g_current->startNs = now();
}

void end() noexcept
{
    if (!g_current)
        return;
    g_current->durationNs = now() - g_current->startNs;
    g_current = nullptr;
    publish(g_head);
}

bool recording() noexcept
{
    return g_current != nullptr;
}

Scope::Scope(uint32_t category, const char* name) noexcept : m_event(nullptr)
{
    if (g_current && (g_current->mask & category))
    {
        m_event = append(Kind::eScope, name, category, 0);
        if (m_event)
            ++g_depth;
    }
}

Scope::~Scope() noexcept
{
    if (m_event)
    {
        --g_depth;
        m_event->durationNs = now() - g_current->startNs - m_event->startNs;
    }
}

void value(Kind kind, const char* name, int64_t number) noexcept
{
    if (g_current)
        append(kind, name, 0, number);
}

const Frame* front() noexcept
{
    auto t = readLocal(g_tail);
    return t == acquire(g_head) ? nullptr : &g_frames[t % kHistory];
}

void pop() noexcept
{
    if (front())
        publish(g_tail);
}

uint64_t droppedFrames() noexcept
{
    return readLocal(g_dropped);
}
} // namespace tickscope
