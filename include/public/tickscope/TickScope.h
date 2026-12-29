/** @file
 * @brief Allocation-free, frame-oriented instrumentation for C++17.
 *
 * One coordinator brackets each tick. Register each writer once, dispatch only
 * after begin(), then join all writers before end(). Exactly one consumer owns
 * the interval from front() through pop(). Use string literals for labels.
 */
#pragma once

#if defined(TICKSCOPE_WASM_SINGLE)
#if !defined(__wasm32__) || defined(__wasm_atomics__)
#error TICKSCOPE_WASM_SINGLE requires single-threaded wasm32
#endif
#include <stdint.h>
#else
#include <cstdint>
#endif

#ifndef TICKSCOPE_ENABLED
/// Set consistently per target. Zero erases all instrumentation argument evaluation.
#define TICKSCOPE_ENABLED 0
#endif

/// Instrumentation, immutable capture records and optional Linux streaming.
namespace tickscope
{
/// Capture policy sampled once by the coordinator at the start of each tick.
enum class Mode : uint8_t
{
    eOff,                     ///< Suppress publication and recording.
    eStatistics,              ///< Collect counters and markers without timed scopes.
    eDetail,                  ///< Also time scopes selected by the category mask.
    Off = eOff,               ///< Compatibility spelling for 0.1 clients.
    Statistics = eStatistics, ///< Compatibility spelling for 0.1 clients.
    Detail = eDetail          ///< Compatibility spelling for 0.1 clients.
};

/// Stable numeric tags consumed by the browser capture decoder.
enum class Kind : uint8_t
{
    eScope,             ///< Inclusive interval with a recorded nesting level.
    eCounter,           ///< Signed sample at a point in time.
    eMarker,            ///< Instant annotated with an application value.
    Scope = eScope,     ///< Compatibility spelling for 0.1 captures.
    Counter = eCounter, ///< Compatibility spelling for 0.1 captures.
    Marker = eMarker    ///< Compatibility spelling for 0.1 captures.
};

#if defined(TICKSCOPE_WASM_SINGLE)
constexpr unsigned kMaxThreads = 1; ///< One synchronous writer on the browser event loop.
constexpr unsigned kHistory = 8;    ///< Bounded backlog between browser inspector polls.
#else
constexpr unsigned kMaxThreads = 16; ///< Exclusive upper bound for a writer slot.
constexpr unsigned kHistory = 64;    ///< Maximum pending frames before producers start dropping ticks.
#endif
constexpr unsigned kMaxEvents = 512;         ///< Shared per-lane budget across all event kinds per tick.
constexpr unsigned MaxThreads = kMaxThreads; ///< Legacy spelling for the slot bound.
constexpr unsigned MaxEvents = kMaxEvents;   ///< Legacy spelling for the event bound.
constexpr unsigned History = kHistory;       ///< Legacy spelling for the pending frame bound.

/// One immutable observation after publication. Only read entries below Lane::count.
struct Event
{
    const char* name;    ///< Borrowed immutable label valid through pop().
    uint64_t startNs;    ///< Nanoseconds relative to Frame::startNs.
    uint64_t durationNs; ///< Inclusive elapsed nanoseconds. Zero for instantaneous events.
    int64_t value;       ///< Counter sample or marker payload. Zero for scopes.
    uint32_t category;   ///< Application mask for a timed region. Zero for samples.
    uint16_t depth;      ///< Recorded parent count. Filtered parents do not increase depth.
    Kind kind;           ///< Selects how the consumer interprets duration and value.
};

/// A single writer's events in reservation order. Slots are reused every tick.
struct alignas(64) Lane
{
    const char* name;         ///< Borrowed thread label. Ignore when count is zero.
    uint32_t count;           ///< Number of valid entries starting at events[0].
    uint32_t lost;            ///< Events rejected after this lane filled on this tick.
    Event events[kMaxEvents]; ///< Only the occupied prefix belongs to this frame.
};

/// Read-only capture view. The recorder retains storage and reuses it after pop().
struct Frame
{
    uint64_t tick;           ///< Application sequence, allowed to skip values.
    uint64_t startNs;        ///< Monotonic nanoseconds from an unspecified epoch.
    uint64_t durationNs;     ///< Wall time from recording start through the final worker join.
    uint64_t dropped;        ///< Cumulative full-ring losses sampled when this frame opened.
    uint32_t mask;           ///< Enabled scope bits. Statistics mode clears these bits.
    Mode mode;               ///< Mode selected when recording began.
    Lane lanes[kMaxThreads]; ///< Indexed by assigned thread slot, including unused slots.
};

#if TICKSCOPE_ENABLED
/**
 * @brief Open a frame before dispatching work. Never overlap two frames.
 *
 * @param tick Application tick identifier.
 * @param mode Fixed capture policy for this tick.
 * @param mask A scope is selected if any category bit intersects this mask.
 * @note A full ring drops the new frame. Pair every call with end() even when off.
 */
void begin(uint64_t tick, Mode mode, uint32_t mask = ~0u) noexcept;

/// Publish after all scopes have closed and all writers have synchronized with the coordinator.
void end() noexcept;

/**
 * @brief Register the calling thread outside any open scope.
 *
 * @param slot Unique zero-based lane below kMaxThreads. Never share a live lane.
 * @param name Immutable thread label retained by reference through the last affected pop().
 */
void thread(unsigned slot, const char* name) noexcept;

/**
 * @brief Peek from the single consumer thread.
 *
 * @return Null when empty, otherwise a borrowed frame valid until pop().
 */
const Frame* front() noexcept;

/// Release the oldest frame and invalidate all borrowed views of it. Empty queues are unchanged.
void pop() noexcept;

/** @return Process-wide count of ticks rejected for lack of queue space. */
uint64_t droppedFrames() noexcept;

/** @return True when a frame is open. Call on synchronized writers only. */
bool recording() noexcept;

/**
 * @brief Sample an instantaneous event on the calling thread.
 *
 * @param kind Use Kind::eCounter or Kind::eMarker.
 * @param name Immutable label valid until the frame is consumed.
 * @param number Signed sample. Keep within 53 significant bits for exact browser integers.
 */
void value(Kind kind, const char* name, int64_t number) noexcept;

/// Noncopyable timed region. Destroy in reverse nesting order on the creating thread.
class Scope
{
public:
    /**
     * @brief Reserve a timed event when detail mode and the category allow it.
     *
     * @param category Application-defined selection bits.
     * @param name Borrowed immutable label valid through consumption.
     */
    Scope(uint32_t category, const char* name) noexcept;
    /// Finish the interval before the coordinator publishes the frame.
    ~Scope() noexcept;
    /// A second owner could close the same event twice.
    Scope(const Scope&) = delete;
    /// An active scope cannot be rebound to a different lane.
    Scope& operator=(const Scope&) = delete;

private:
    Event* m_event; ///< Borrowed reservation for this scope. Null when filtered or full.
};
#endif
} // namespace tickscope

#if TICKSCOPE_ENABLED
/// Concatenate two already-expanded tokens for a unique local scope variable.
#define TS_JOIN_I(a, b) a##b
/// Expand the source line before token concatenation.
#define TS_JOIN(a, b) TS_JOIN_I(a, b)
/**
 * @brief Time the enclosing block. Put each invocation on its own source line.
 *
 * @param category Bit mask selected at frame start.
 * @param name Immutable scope label.
 */
#define TS_SCOPE(category, name) ::tickscope::Scope TS_JOIN(tsScope_, __LINE__)((category), (name))
/// Emit an instantaneous sample only when the current frame accepts observations.
#define TS_VALUE(k, n, v)                                                                                              \
    do                                                                                                                 \
    {                                                                                                                  \
        if (::tickscope::recording())                                                                                  \
            ::tickscope::value(::tickscope::Kind::k, (n), (v));                                                        \
    } while (0)
/// Sample signed expression v under persistent label n.
#define TS_COUNTER(n, v) TS_VALUE(eCounter, n, v)
/// Attach integer payload v to the instantaneous event named n.
#define TS_MARK(n, v) TS_VALUE(eMarker, n, v)
/// Register lane i with a persistent label n. See tickscope::thread().
#define TS_THREAD(i, n) ::tickscope::thread((i), (n))
/// Open tick t with mode m and scope selection mask. See tickscope::begin().
#define TS_BEGIN(t, m, mask) ::tickscope::begin((t), (m), (mask))
/// Publish the current tick after the last worker has joined.
#define TS_END() ::tickscope::end()
#else
#define TS_SCOPE(...) ((void)0)
#define TS_COUNTER(...) ((void)0)
#define TS_MARK(...) ((void)0)
#define TS_THREAD(...) ((void)0)
#define TS_BEGIN(...) ((void)0)
#define TS_END() ((void)0)
#endif
