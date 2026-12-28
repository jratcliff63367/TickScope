#include "TickScope.h"
#include <atomic>
#include <cassert>
#include <chrono>

namespace tickscope
{
namespace
{
Frame frames[History];
alignas(64) std::atomic<uint64_t> head{0};
alignas(64) std::atomic<uint64_t> tail{0};
std::atomic<uint64_t> dropped{0};
Frame *current = nullptr;
thread_local unsigned slot = MaxThreads;
thread_local const char *label = nullptr;
thread_local uint16_t depth = 0;

uint64_t now() noexcept
{
    return std::chrono::duration_cast<std::chrono::nanoseconds>(
               std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
Event *append(Kind kind, const char *name, uint32_t category, int64_t number) noexcept
{
    if (slot >= MaxThreads)
        return nullptr;
    Lane &lane = current->lanes[slot];
    if (lane.count == MaxEvents)
    {
        ++lane.lost;
        return nullptr;
    }
    lane.name = label;
    auto &e = lane.events[lane.count++];
    e = {name, now() - current->startNs, 0, number, category, depth, kind};
    return &e;
}
} // namespace
void thread(unsigned i, const char *name) noexcept
{
    assert(depth == 0 && i < MaxThreads);
    slot = i;
    label = name;
}
void begin(uint64_t tick, Mode mode, uint32_t mask) noexcept
{
    assert(!current);
    if (mode == Mode::Off)
        return;
    auto h = head.load(std::memory_order_relaxed);
    if (h - tail.load(std::memory_order_acquire) >= History)
    {
        ++dropped;
        return;
    }
    current = &frames[h % History];
    current->tick = tick;
    current->mode = mode;
    current->mask = mode == Mode::Detail ? mask : 0;
    current->dropped = dropped.load(std::memory_order_relaxed);
    for (auto &lane : current->lanes)
    {
        lane.count = 0;
        lane.lost = 0;
    }
    current->startNs = now();
}
void end() noexcept
{
    if (!current)
        return;
    current->durationNs = now() - current->startNs;
    current = nullptr;
    head.fetch_add(1, std::memory_order_release);
}
bool recording() noexcept
{
    return current != nullptr;
}
Scope::Scope(uint32_t category, const char *name) noexcept : mEvent(nullptr)
{
    if (current && (current->mask & category))
    {
        mEvent = append(Kind::Scope, name, category, 0);
        if (mEvent)
            ++depth;
    }
}
Scope::~Scope() noexcept
{
    if (mEvent)
    {
        --depth;
        mEvent->durationNs = now() - current->startNs - mEvent->startNs;
    }
}
void value(Kind kind, const char *name, int64_t number) noexcept
{
    if (current)
        append(kind, name, 0, number);
}
const Frame *front() noexcept
{
    auto t = tail.load(std::memory_order_relaxed);
    return t == head.load(std::memory_order_acquire) ? nullptr : &frames[t % History];
}
void pop() noexcept
{
    if (front())
        tail.fetch_add(1, std::memory_order_release);
}
uint64_t droppedFrames() noexcept
{
    return dropped.load(std::memory_order_relaxed);
}
} // namespace tickscope
