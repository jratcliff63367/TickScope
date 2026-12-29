/** @file
 * @brief Recorder and serialization invariants.
 */

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <tickscope/TickStream.h>

/**
 * @brief Check that disabled macros discard argument side effects.
 *
 * @return True when no test expression ran.
 */
bool compiledOut();
/// Fail immediately with the source location of the broken invariant.
#define CHECK(x)                                                                                                       \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(x))                                                                                                      \
        {                                                                                                              \
            std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x);                                                  \
            std::exit(1);                                                                                              \
        }                                                                                                              \
    } while (0)

/**
 * @brief Check capture ordering, overflow, worker isolation and concurrent consumption.
 *
 * @return Zero after all assertions pass.
 */
int main()
{
    using namespace tickscope;
    CHECK(compiledOut());
    TS_THREAD(0, "A");
    int calls = 0;
    TS_BEGIN(0, Mode::eOff, ~0u);
    {
        TS_SCOPE(1, "Off");
        TS_COUNTER("Skip", ++calls);
    }
    TS_END();
    CHECK(!front() && calls == 0);
    TS_BEGIN(1, Mode::eStatistics, ~0u);
    {
        TS_SCOPE(1, "Skip");
        TS_COUNTER("A", 4);
        TS_MARK("M", 12);
    }
    TS_END();
    CHECK(front()->lanes[0].count == 2);
    CHECK(front()->lanes[0].events[1].kind == Kind::eMarker);
    pop();
    TS_BEGIN(2, Mode::eDetail, 1);
    {
        TS_SCOPE(1, "root");
        TS_SCOPE(2, "filtered");
        TS_SCOPE(1, "child");
        TS_COUNTER("quote\"\\", -73);
        std::thread worker([] {
            TS_THREAD(1, "B");
            TS_SCOPE(1, "other");
        });
        worker.join();
    }
    TS_END();
    auto f = front();
    CHECK(f && f->lanes[1].count == 1 && f->lanes[0].count == 3);
    auto e = f->lanes[0].events;
    CHECK(e[0].depth == 0 && e[1].depth == 1 && e[2].value == -73);
    CHECK(e[0].startNs <= e[1].startNs && e[0].startNs + e[0].durationNs >= e[1].startNs + e[1].durationNs);
    CHECK(encode(*f).find("quote\\\"\\\\") != std::string::npos);
    pop();
    TS_BEGIN(3, Mode::eDetail, 1);
    for (unsigned i = 0; i < kMaxEvents + 9; ++i)
    {
        TS_SCOPE(1, "many");
    }
    TS_END();
    CHECK(front()->lanes[0].lost == 9);
    pop();
    for (unsigned t = 0; t < kHistory + 7; ++t)
    {
        TS_BEGIN(t, Mode::eStatistics, 1);
        TS_END();
    }
    CHECK(droppedFrames() == 7);
    for (unsigned t = 0; t < kHistory; ++t)
    {
        CHECK(front() && front()->tick == t);
        pop();
    }
    CHECK(!front());
    std::atomic<bool> finished{false};
    std::thread reader([&] {
        unsigned last = 0;
        while (!finished.load() || front())
        {
            auto p = front();
            if (!p)
            {
                std::this_thread::yield();
                continue;
            }
            CHECK(last < p->tick && p->lanes[0].events[0].value == int64_t(p->tick));
            last = p->tick;
            pop();
        }
        CHECK(last > 0);
    });
    for (unsigned i = 1; i <= 50000; ++i)
    {
        TS_BEGIN(i, Mode::eDetail, 1);
        TS_COUNTER("tick", i);
        TS_END();
    }
    finished = true;
    reader.join();
    std::puts("PASS compile-out, runtime modes, filtering, nesting, lanes, escaping, overflow, FIFO, "
              "concurrent drain");
}
