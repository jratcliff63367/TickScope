#include "TickScope.h"
#if TICKSCOPE_ENABLED
#include "TickStream.h"
#endif
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <mutex>
#include <queue>
#include <sstream>
#include <thread>
#include <vector>
using namespace std;
using namespace std::chrono;
namespace
{
enum Category : unsigned
{
    Main = 1,
    Physics = 2,
    Planning = 4,
    Network = 8,
    Queue = 16,
    Memory = 32
};
constexpr int Period = 16667;
volatile sig_atomic_t stopping = 0;
thread_local volatile unsigned sink = 0;
// Burn actual thread CPU time, regardless of preemption. No game calculations.
int64_t cpuNs()
{
    timespec t{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return t.tv_sec * 1000000000LL + t.tv_nsec;
}
void burn(int us)
{
    if (!us)
        return;
    auto end = cpuNs() + us * 1000LL;
    unsigned x = 31;
    do
    {
        for (int i = 0; i < 1024; i++)
            x = x * 1664525u + 1013904223u;
    } while (cpuNs() < end);
    sink = x;
}
struct Controls
#if TICKSCOPE_ENABLED
    : tickscope::Transport
#endif
{
    atomic<int> mode{2}, mask{63}, players{8}, rate{60}, workers{3}, pressure{0}, allocs{0}, budget{32};
    atomic<bool> spike{false}, burst{false};
    atomic<uint64_t> tick{0};
    void command(const string &s)
    {
        istringstream input(s);
        string key, extra;
        int v;
        if (!(input >> key >> v) || input >> extra)
            return;
        if (key == "mode")
            mode = clamp(v, 0, 2);
        if (key == "mask")
            mask = v & 63;
        if (key == "players")
            players = clamp(v, 1, 2000);
        if (key == "rate")
            rate = clamp(v, 0, 200);
        if (key == "workers")
            workers = clamp(v, 1, 3);
        if (key == "pressure")
            pressure = clamp(v, 0, 2000);
        if (key == "allocs")
            allocs = clamp(v, 0, 512);
        if (key == "budget")
            budget = clamp(v, 1, 128);
        if (key == "spike")
            spike = true;
        if (key == "burst")
            burst = true;
    }
    string status() const
    {
        ostringstream s;
        s << "{\"mode\":" << mode << ",\"mask\":" << mask << ",\"players\":" << players << ",\"rate\":" << rate
          << ",\"workers\":" << workers << ",\"pressure\":" << pressure << ",\"allocs\":" << allocs
          << ",\"budget\":" << budget << ",\"tick\":" << tick << "}";
        return s.str();
    }
};
struct Job
{
    int players, bullets, workers, pressure;
};
class Pool
{
    mutex lock, contention;
    condition_variable wake, finished;
    unsigned generation = 0;
    int remaining = 0;
    bool stop = false;
    Job job{};
    vector<thread> threads;
    void worker(int id)
    {
        static const char *names[] = {"Physics 1", "Physics 2", "Physics 3", "AI", "Network"};
        TS_THREAD(id + 1, names[id]);
        (void)names;
        unsigned seen = 0;
        for (;;)
        {
            unique_lock<mutex> guard(lock);
            wake.wait(guard, [&] { return stop || generation != seen; });
            if (stop)
                return;
            seen = generation;
            Job j = job;
            guard.unlock();
            if (id >= 3 || id < j.workers)
                work(id, j);
            guard.lock();
            if (!--remaining)
                finished.notify_one();
        }
    }
    void work(int id, Job j)
    {
        if (id < 3)
        {
            TS_SCOPE(Physics, "Physics");
            {
                TS_SCOPE(Physics, "Broad phase");
                burn((1600 + j.players * 3) / j.workers);
            }
            {
                TS_SCOPE(Physics, "Narrow phase");
                burn((1800 + j.bullets * 3) / j.workers);
            }
            {
                TS_SCOPE(Physics, "Resolution");
                burn(200);
            }
        }
        else if (id == 3)
        {
            TS_SCOPE(Planning, "AI update");
            {
                TS_SCOPE(Planning, "Perception");
                burn(450 + j.players);
            }
            {
                TS_SCOPE(Planning, "Planning");
                burn(250 + j.players * 2);
            }
        }
        else
        {
            TS_SCOPE(Network, "Network");
            {
                TS_SCOPE(Network, "Encode");
                burn(240 + j.players);
            }
            {
                TS_SCOPE(Network, "Decode");
                burn(180);
            }
        }
        if (j.pressure)
        {
            unique_lock<mutex> hold(contention, defer_lock);
            {
                TS_SCOPE(Main, "Mutex wait");
                hold.lock();
            }
            {
                TS_SCOPE(Main, "Critical section");
                burn(j.pressure);
            }
        }
    }

  public:
    Pool()
    {
        for (int i = 0; i < 5; ++i)
            threads.emplace_back(&Pool::worker, this, i);
    }
    void launch(Job j)
    {
        lock_guard<mutex> g(lock);
        job = j;
        remaining = 5;
        ++generation;
        wake.notify_all();
    }
    void wait()
    {
        unique_lock<mutex> g(lock);
        finished.wait(g, [&] { return !remaining; });
    }
    ~Pool()
    {
        {
            lock_guard<mutex> g(lock);
            stop = true;
            wake.notify_all();
        }
        for (auto &t : threads)
            t.join();
    }
};
struct Work
{
    uint64_t origin;
    int generation;
};
struct Arena
{
    Pool pool;
    queue<Work> events;
    uint64_t checksum = 0;
    void step(Controls &c, uint64_t tick)
    {
        TS_SCOPE(Main, "Simulation");
        int players = c.players, bullets = players * c.rate / 20 + int(tick % 33), allocs = c.allocs,
            budget = c.budget;
        TS_COUNTER("Players", players);
        TS_COUNTER("Bullets", bullets);
        TS_COUNTER("Shield tests", bullets * (2 + tick % 5));
        pool.launch({players, bullets, c.workers, c.pressure});
        {
            TS_SCOPE(Main, "Controllers");
            burn(340 + int(tick % 17) * 21);
        }
        if (c.burst.exchange(false))
        {
            TS_MARK("Cascade", tick);
            if (events.size() < 4096)
                events.push({tick, 0});
        }
        int processed = 0;
        [[maybe_unused]] auto cause = events.empty() ? tick : events.front().origin;
        {
            TS_SCOPE(Queue, "Drain queue");
            while (!events.empty() && processed < budget)
            {
                auto w = events.front();
                events.pop();
                {
                    TS_SCOPE(Queue, "Explosion");
                    burn(105);
                }
                if (w.generation < 5 && events.size() + 3 <= 4096)
                    for (int i = 0; i < 3; ++i)
                        events.push({w.origin, w.generation + 1});
                ++processed;
            }
            if (processed)
                TS_MARK("Cause tick", cause);
        }
        TS_COUNTER("Explosions", processed);
        TS_COUNTER("Queue depth", events.size());
        TS_COUNTER("Oldest ticks", events.empty() ? 0 : tick - events.front().origin);
        {
            TS_SCOPE(Memory, "Allocation churn");
            for (int i = 0; i < allocs; ++i)
            {
                auto *p = new volatile unsigned char[4096];
                p[0] = 1;
                p[4095] = 2;
                delete[] p;
            }
            TS_COUNTER("Allocated bytes", allocs * 4096);
        }
        if (c.spike.exchange(false))
        {
            TS_MARK("CPU spike", tick);
            TS_SCOPE(Main, "Injected stall");
            burn(23000);
        }
        {
            TS_SCOPE(Main, "Join workers");
            pool.wait();
        }
        checksum = checksum * 31 + bullets + processed * 17 + events.size();
    }
};
} // namespace
int main(int argc, char **argv)
try
{
    Controls c;
    int port = 9140, ticks = 0;
    for (int i = 1; i < argc; i += 2)
    {
        if (i + 1 >= argc)
            throw invalid_argument("expected --option value");
        string key = argv[i];
        int v = stoi(argv[i + 1]);
        if (key == "--port")
            port = v;
        else if (key == "--ticks")
            ticks = v;
        else if (key == "--players" || key == "--mode" || key == "--workers" || key == "--burst")
            c.command(key.substr(2) + " " + to_string(v));
        else
            throw invalid_argument("unknown option");
    }
    signal(SIGINT, [](int) { stopping = 1; });
    signal(SIGTERM, [](int) { stopping = 1; });
    TS_THREAD(0, "Main");
#if TICKSCOPE_ENABLED
    auto stream = tickscope::Stream::create(port, c);
    fprintf(stderr, "Profiled synthetic workload • TCP 127.0.0.1:%d\n", port);
#else
    (void)port;
    fprintf(stderr, "Synthetic baseline • instrumentation compiled out\n");
#endif
    Arena arena;
    auto next = steady_clock::now();
    uint64_t i = 0;
    while (!stopping && (!ticks || i < uint64_t(ticks)))
    {
        c.tick = ++i;
#if TICKSCOPE_ENABLED
        auto processCpu = []() {
            timespec t{};
            clock_gettime(CLOCK_PROCESS_CPUTIME_ID, &t);
            return t.tv_sec * 1000000LL + t.tv_nsec / 1000;
        };
#endif
        TS_BEGIN(i, tickscope::Mode(c.mode.load()), c.mask.load());
#if TICKSCOPE_ENABLED
        auto cpuStart = tickscope::recording() ? processCpu() : 0;
#endif
        arena.step(c, i);
        TS_COUNTER("Process CPU us", processCpu() - cpuStart);
        TS_END();
        next += microseconds(Period);
        this_thread::sleep_until(next);
        if (steady_clock::now() > next + milliseconds(100))
            next = steady_clock::now();
    }
#if TICKSCOPE_ENABLED
    stream->release();
#endif
    printf("ticks=%llu checksum=%llu\n", (unsigned long long)i, (unsigned long long)arena.checksum);
    return 0;
}
catch (const exception &e)
{
    fprintf(stderr, "%s\n", e.what());
    return 1;
}
