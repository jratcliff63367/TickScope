/** @file
 * @brief Synthetic single-thread client exercising the portable recorder without a C++ runtime.
 */
#include <tickscope/TickScope.h>

namespace
{
/// @param state Incoming deterministic checksum.
/// @param iterations Number of arithmetic rounds, independent of instrumentation.
/// @return Updated checksum, observable by the browser to prevent dead-code elimination.
uint32_t burn(uint32_t state, uint32_t iterations) noexcept
{
    for (uint32_t i = 0; i < iterations; ++i)
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
    }
    return state;
}
} // namespace

/**
 * @brief Execute one bounded synthetic tick. No actual game systems are simulated.
 * @param tick Sequence supplied by the host.
 * @param mode Recording policy from zero (off) through two (detail).
 * @param mask Category bits sampled at entry.
 * @param burst Nonzero requests one additional batch of arithmetic.
 * @return Deterministic workload checksum for comparing instrumented and baseline builds.
 */
extern "C" uint32_t runTick(uint32_t tick, uint32_t mode, uint32_t mask, uint32_t burst) noexcept
{
    TS_THREAD(0, "Browser");
    TS_BEGIN(tick, static_cast<tickscope::Mode>(mode), mask);
    uint32_t state = tick | 1u;
    {
        TS_SCOPE(1, "Client tick");
        {
            TS_SCOPE(2, "Synthetic physics");
            state = burn(state, 200000);
            TS_COUNTER("Bullets", 100 + tick % 200);
        }
        {
            TS_SCOPE(16, "Work queue");
            state = burn(state, 100000);
            TS_COUNTER("Queue depth", burst ? 128 : tick % 16);
            if (burst)
            {
                TS_MARK("Synthetic burst", tick);
                state = burn(state, 2000000);
            }
        }
    }
    TS_END();
    return state;
}
