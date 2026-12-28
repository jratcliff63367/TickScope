#pragma once
#include <cstdint>

#ifndef TICKSCOPE_ENABLED
#define TICKSCOPE_ENABLED 0
#endif

namespace tickscope
{
enum class Mode : uint8_t
{
    Off,
    Statistics,
    Detail
};
enum class Kind : uint8_t
{
    Scope,
    Counter,
    Marker
};
constexpr unsigned MaxThreads = 16, MaxEvents = 512, History = 64;

// All labels must be immutable and live until the recorder has drained.
struct Event
{
    const char *name;
    uint64_t startNs, durationNs;
    int64_t value;
    uint32_t category;
    uint16_t depth;
    Kind kind;
};
struct alignas(64) Lane
{
    const char *name;
    uint32_t count, lost;
    Event events[MaxEvents];
};
struct Frame
{
    uint64_t tick, startNs, durationNs, dropped;
    uint32_t mask;
    Mode mode;
    Lane lanes[MaxThreads];
};
#if TICKSCOPE_ENABLED
// One producer coordinator. Call begin before dispatch and end after joining workers.
void begin(uint64_t tick, Mode mode, uint32_t mask = ~0u) noexcept;
void end() noexcept;
void thread(unsigned slot, const char *name) noexcept;
// One consumer. Frame pointers are borrowed until pop().
const Frame *front() noexcept;
void pop() noexcept;
uint64_t droppedFrames() noexcept;
bool recording() noexcept;
void value(Kind kind, const char *name, int64_t number) noexcept;
class Scope
{
  public:
    Scope(uint32_t category, const char *name) noexcept;
    ~Scope() noexcept;
    Scope(const Scope &) = delete;
    Scope &operator=(const Scope &) = delete;

  private:
    Event *mEvent;
};
#endif
} // namespace tickscope
#if TICKSCOPE_ENABLED
#define TS_JOIN_I(a, b) a##b
#define TS_JOIN(a, b) TS_JOIN_I(a, b)
#define TS_SCOPE(category, name) ::tickscope::Scope TS_JOIN(tsScope_, __LINE__)((category), (name))
#define TS_VALUE(k, n, v)                                                                                      \
    do                                                                                                         \
    {                                                                                                          \
        if (::tickscope::recording())                                                                          \
            ::tickscope::value(::tickscope::Kind::k, (n), (v));                                                \
    } while (0)
#define TS_COUNTER(n, v) TS_VALUE(Counter, n, v)
#define TS_MARK(n, v) TS_VALUE(Marker, n, v)
#define TS_THREAD(i, n) ::tickscope::thread((i), (n))
#define TS_BEGIN(t, m, mask) ::tickscope::begin((t), (m), (mask))
#define TS_END() ::tickscope::end()
#else
#define TS_SCOPE(...) ((void)0)
#define TS_COUNTER(...) ((void)0)
#define TS_MARK(...) ((void)0)
#define TS_THREAD(...) ((void)0)
#define TS_BEGIN(...) ((void)0)
#define TS_END() ((void)0)
#endif
