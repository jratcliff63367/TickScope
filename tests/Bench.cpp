#include "TickScope.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
using namespace tickscope;
template <class F> void measure(const char *what, Mode mode, unsigned mask, F func)
{
    double runs[11]{};
    using Clock = std::chrono::steady_clock;
    for (int i = -1; i < 11; i++)
    {
        unsigned long long elapsed = 0;
        for (int j = 0; j < 2000; j++)
        {
            TS_BEGIN(j, mode, mask);
            auto start = Clock::now();
            for (int k = 0; k < 256; k++)
            {
                asm volatile("" ::: "memory");
                func();
            }
            elapsed += std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
            TS_END();
            pop();
        }
        if (i >= 0)
            runs[i] = double(elapsed) / (256 * 2000);
    }
    std::sort(runs, runs + 11);
    std::printf("%-20s %.2f ns/op median\n", what, runs[5]);
}
int main()
{
    TS_THREAD(0, "Bench");
    auto scope = []() { TS_SCOPE(1, "Test"); };
    measure("empty loop", Mode::Off, 0, []() {});
    measure("runtime off", Mode::Off, 1, scope);
    measure("category off", Mode::Detail, 2, scope);
    measure("scope pair", Mode::Detail, 1, scope);
    measure("counter", Mode::Statistics, 0, []() { TS_COUNTER("Test", 1); });
}
