#include "TickStream.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <thread>

bool compiledOut();
#define CHECK(x)                                                                                               \
    do                                                                                                         \
    {                                                                                                          \
        if (!(x))                                                                                              \
        {                                                                                                      \
            std::fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x);                                          \
            std::exit(1);                                                                                      \
        }                                                                                                      \
    } while (0)
int main()
{
    using namespace tickscope;
    CHECK(compiledOut());
    TS_THREAD(0, "A");
    int calls = 0;
    TS_BEGIN(0, Mode::Off, ~0u);
    {
        TS_SCOPE(1, "Off");
        TS_COUNTER("Skip", ++calls);
    }
    TS_END();
    CHECK(!front() && calls == 0);
    TS_BEGIN(1, Mode::Statistics, ~0u);
    {
        TS_SCOPE(1, "Skip");
        TS_COUNTER("A", 4);
        TS_MARK("M", 12);
    }
    TS_END();
    CHECK(front()->lanes[0].count == 2);
    CHECK(front()->lanes[0].events[1].kind == Kind::Marker);
    pop();
    TS_BEGIN(2, Mode::Detail, 1);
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
    TS_BEGIN(3, Mode::Detail, 1);
    for (unsigned i = 0; i < MaxEvents + 9; ++i)
    {
        TS_SCOPE(1, "many");
    }
    TS_END();
    CHECK(front()->lanes[0].lost == 9);
    pop();
    for (unsigned t = 0; t < History + 7; ++t)
    {
        TS_BEGIN(t, Mode::Statistics, 1);
        TS_END();
    }
    CHECK(droppedFrames() == 7);
    for (unsigned t = 0; t < History; ++t)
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
        TS_BEGIN(i, Mode::Detail, 1);
        TS_COUNTER("tick", i);
        TS_END();
    }
    finished = true;
    reader.join();
    std::puts("PASS compile-out, runtime modes, filtering, nesting, lanes, escaping, overflow, FIFO, "
              "concurrent drain");
}
