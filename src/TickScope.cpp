/** @file
 * @brief Single-producer frame publication with one lane per synchronized writer.
 */

#include <tickscope/TickScope.h>
#include <atomic>
#include <cassert>
#include <chrono>

namespace tickscope
{
namespace
{
Frame g_frames[kHistory]; ///< Preallocated ring. A slot cannot be reused until the consumer releases it.
alignas(64) std::atomic<uint64_t> g_head{0}; ///< Published count. Release exposes completed writes.
alignas(64) std::atomic<uint64_t> g_tail{0}; ///< Number returned by the reader. Acquire before reusing a slot.
std::atomic<uint64_t> g_dropped{0};          ///< Full-ring rejection count, independent of per-lane overflow.
Frame* g_current = nullptr; ///< Coordinator publishes this pointer to workers through the caller’s dispatch barrier.
thread_local unsigned g_slot = kMaxThreads; ///< Unregistered sentinel until this writer claims a lane.
thread_local const char* g_label = nullptr; ///< Borrowed name for subsequent writes on this thread.
thread_local uint16_t g_depth = 0;          ///< Number of successfully reserved open scopes on this thread.

/**
 * @brief Read the recorder clock.
 *
 * @return Monotonic nanoseconds. The epoch is process platform dependent.
 */
uint64_t now() noexcept
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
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
    assert(g_depth == 0 && slot < kMaxThreads);
    g_slot = slot;
    g_label = name;
}

void begin(uint64_t tick, Mode mode, uint32_t mask) noexcept
{
    assert(!g_current);
    if (mode == Mode::eOff)
        return;
    auto h = g_head.load(std::memory_order_relaxed);
    if (h - g_tail.load(std::memory_order_acquire) >= kHistory)
    {
        ++g_dropped;
        return;
    }
    g_current = &g_frames[h % kHistory];
    g_current->tick = tick;
    g_current->mode = mode;
    g_current->mask = mode == Mode::eDetail ? mask : 0;
    g_current->dropped = g_dropped.load(std::memory_order_relaxed);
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
    g_head.fetch_add(1, std::memory_order_release);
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
    auto t = g_tail.load(std::memory_order_relaxed);
    return t == g_head.load(std::memory_order_acquire) ? nullptr : &g_frames[t % kHistory];
}

void pop() noexcept
{
    if (front())
        g_tail.fetch_add(1, std::memory_order_release);
}

uint64_t droppedFrames() noexcept
{
    return g_dropped.load(std::memory_order_relaxed);
}
} // namespace tickscope
