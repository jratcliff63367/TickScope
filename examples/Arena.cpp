/** @file
 * @brief Multithreaded synthetic workload for comparing profiled and baseline builds.
 */

#include <tickscope/TickScope.h>
#if TICKSCOPE_ENABLED
#include <tickscope/TickStream.h>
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
constexpr unsigned kMain = 1;              ///< Coordinator and lock timing bit.
constexpr unsigned kPhysics = 2;           ///< Synthetic collision workload bit.
constexpr unsigned kPlanning = 4;          ///< Synthetic decision workload bit.
constexpr unsigned kNetwork = 8;           ///< Synthetic serialization workload bit.
constexpr unsigned kQueue = 16;            ///< Deferred work timing bit.
constexpr unsigned kMemory = 32;           ///< Allocation timing bit.
constexpr int kPeriod = 16667;             ///< Target microseconds between synthetic ticks.
volatile sig_atomic_t g_stopping = 0;      ///< Signal-safe request to exit between ticks.
thread_local volatile unsigned g_sink = 0; ///< Observable per-thread result prevents arithmetic removal.

// Burn actual thread CPU time, regardless of preemption. No game calculations.
/**
 * @brief Read this thread’s CPU clock.
 *
 * @return Consumed CPU nanoseconds, excluding descheduling.
 */
int64_t cpuNs()
{
    timespec t{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return t.tv_sec * 1000000000LL + t.tv_nsec;
}

/**
 * @brief Spend a bounded amount of thread CPU on arithmetic.
 *
 * @param us Target microseconds. Zero skips the loop.
 */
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
    g_sink = x;
}
/// Atomic settings shared by the simulation and the collector.
struct Controls
#if TICKSCOPE_ENABLED
    : tickscope::Transport
#endif
{
    atomic<int> mode{2};       ///< Requested capture level applied at the next boundary.
    atomic<int> mask{63};      ///< Six selectable scope bits. Counters ignore this mask.
    atomic<int> players{8};    ///< Synthetic participant count used to scale CPU demand.
    atomic<int> rate{60};      ///< Per-player input to the projectile cost formula.
    atomic<int> workers{3};    ///< Number of active synthetic physics lanes, from one to three.
    atomic<int> pressure{0};   ///< Microseconds of CPU time spent holding the contention lock.
    atomic<int> allocs{0};     ///< Requested 4 KiB allocation cycles per tick.
    atomic<int> budget{32};    ///< Maximum deferred events processed in one tick.
    atomic<bool> spike{false}; ///< One-shot request for 23 ms of extra CPU work.
    atomic<bool> burst{false}; ///< One-shot request for a synthetic cascade.
    atomic<uint64_t> tick{0};  ///< Most recent tick started by the coordinator.

    /**
     * @brief Validate and clamp a name and integer pair.
     *
     * @param s Control line. Ignore malformed commands.
     */
    void command(const string& s)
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

    /**
     * @brief Sample controls independently for the viewer.
     *
     * @return JSON status. Individual fields can span a tick boundary.
     */
    string status() const
    {
        ostringstream s;
        s << "{\"mode\":" << mode << ",\"mask\":" << mask << ",\"players\":" << players << ",\"rate\":" << rate
          << ",\"workers\":" << workers << ",\"pressure\":" << pressure << ",\"allocs\":" << allocs
          << ",\"budget\":" << budget << ",\"tick\":" << tick << "}";
        return s.str();
    }
};

/// Immutable inputs shared by all workers for one dispatch.
struct Job
{
    int players;  ///< Simulated population captured at dispatch.
    int bullets;  ///< Synthetic projectile count for this tick.
    int workers;  ///< Active physics lanes sharing the burn budget.
    int pressure; ///< Critical section burn time in microseconds.
};

/// Persistent workers synchronized once per coordinator frame.
class Pool
{
public:
    /// Start five workers that wait for the first dispatch.
    Pool()
    {
        for (int i = 0; i < 5; ++i)
            m_threads.emplace_back(&Pool::_worker, this, i);
    }

    /**
     * @brief Publish the next job after waiting for the previous generation.
     *
     * @param j Inputs copied under the dispatch mutex.
     */
    void launch(Job j)
    {
        lock_guard<mutex> g(m_lock);
        m_job = j;
        m_remaining = 5;
        ++m_generation;
        m_wake.notify_all();
    }

    /// Block until the last worker finishes. Call before ending the capture.
    void wait()
    {
        unique_lock<mutex> g(m_lock);
        m_finished.wait(g, [&] { return !m_remaining; });
    }

    /// Wake and join all workers while their synchronization objects remain alive.
    ~Pool()
    {
        {
            lock_guard<mutex> g(m_lock);
            m_stop = true;
            m_wake.notify_all();
        }
        for (auto& t : m_threads)
            t.join();
    }

private:
    /**
     * @brief Wait for each generation and report completion even on an idle lane.
     *
     * @param id Zero-based worker index. Lane zero belongs to the coordinator.
     */
    void _worker(int id)
    {
        static const char* names[] = {"Physics 1", "Physics 2", "Physics 3", "AI", "Network"};
        TS_THREAD(id + 1, names[id]);
        (void)names;
        unsigned seen = 0;
        for (;;)
        {
            unique_lock<mutex> guard(m_lock);
            m_wake.wait(guard, [&] { return m_stop || m_generation != seen; });
            if (m_stop)
                return;
            seen = m_generation;
            Job j = m_job;
            guard.unlock();
            if (id >= 3 || id < j.workers)
                _work(id, j);
            guard.lock();
            if (!--m_remaining)
                m_finished.notify_one();
        }
    }

    /**
     * @brief Run synthetic CPU spans and optional shared lock contention.
     *
     * @param id Worker index selecting a cost profile.
     * @param j Per-tick work parameters.
     */
    void _work(int id, Job j)
    {
        if (id < 3)
        {
            TS_SCOPE(kPhysics, "Physics");
            {
                TS_SCOPE(kPhysics, "Broad phase");
                burn((1600 + j.players * 3) / j.workers);
            }
            {
                TS_SCOPE(kPhysics, "Narrow phase");
                burn((1800 + j.bullets * 3) / j.workers);
            }
            {
                TS_SCOPE(kPhysics, "Resolution");
                burn(200);
            }
        }
        else if (id == 3)
        {
            TS_SCOPE(kPlanning, "AI update");
            {
                TS_SCOPE(kPlanning, "Perception");
                burn(450 + j.players);
            }
            {
                TS_SCOPE(kPlanning, "Planning");
                burn(250 + j.players * 2);
            }
        }
        else
        {
            TS_SCOPE(kNetwork, "Network");
            {
                TS_SCOPE(kNetwork, "Encode");
                burn(240 + j.players);
            }
            {
                TS_SCOPE(kNetwork, "Decode");
                burn(180);
            }
        }
        if (j.pressure)
        {
            unique_lock<mutex> hold(m_contention, defer_lock);
            {
                TS_SCOPE(kMain, "Mutex wait");
                hold.lock();
            }
            {
                TS_SCOPE(kMain, "Critical section");
                burn(j.pressure);
            }
        }
    }

    mutex m_lock;                  ///< Guards job publication, generation and completion.
    mutex m_contention;            ///< Separate test lock used to induce visible worker stalls.
    condition_variable m_wake;     ///< Notifies sleeping workers of a new generation or shutdown.
    condition_variable m_finished; ///< Wakes the coordinator after every lane has checked in.
    unsigned m_generation = 0;     ///< Dispatch sequence, including idle lanes.
    int m_remaining = 0;           ///< Lanes still owing a completion for this generation.
    bool m_stop = false;           ///< Shutdown request protected by the dispatch mutex.
    Job m_job{};                   ///< Snapshot copied before releasing the dispatch mutex.
    vector<thread> m_threads;      ///< Five persistent lanes joined by the destructor.
};

/// One deferred event with enough information for bounded fan-out.
struct Work
{
    uint64_t origin; ///< Tick that started this cascade.
    int generation;  ///< Distance from the root event. Five is the last level.
};

/// Synthetic test driver. No gameplay or physics engine is involved.
struct Arena
{
    Pool pool;             ///< Owns workers throughout the experiment.
    queue<Work> events;    ///< FIFO of pending synthetic events retained between ticks.
    uint64_t checksum = 0; ///< Deterministic workload fingerprint for comparing builds.

    /**
     * @brief Dispatch workers, drain a bounded event batch and join before return.
     *
     * @param c Live controls, sampled on the coordinator.
     * @param tick Monotonic simulation sequence.
     */
    void step(Controls& c, uint64_t tick)
    {
        TS_SCOPE(kMain, "Simulation");
        int players = c.players, bullets = players * c.rate / 20 + int(tick % 33), allocs = c.allocs, budget = c.budget;
        TS_COUNTER("Players", players);
        TS_COUNTER("Bullets", bullets);
        TS_COUNTER("Shield tests", bullets * (2 + tick % 5));
        pool.launch({players, bullets, c.workers, c.pressure});
        {
            TS_SCOPE(kMain, "Controllers");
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
            TS_SCOPE(kQueue, "Drain queue");
            while (!events.empty() && processed < budget)
            {
                auto w = events.front();
                events.pop();
                {
                    TS_SCOPE(kQueue, "Explosion");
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
            TS_SCOPE(kMemory, "Allocation churn");
            for (int i = 0; i < allocs; ++i)
            {
                auto* p = new volatile unsigned char[4096];
                p[0] = 1;
                p[4095] = 2;
                delete[] p;
            }
            TS_COUNTER("Allocated bytes", allocs * 4096);
        }
        if (c.spike.exchange(false))
        {
            TS_MARK("CPU spike", tick);
            TS_SCOPE(kMain, "Injected stall");
            burn(23000);
        }
        {
            TS_SCOPE(kMain, "Join workers");
            pool.wait();
        }
        checksum = checksum * 31 + bullets + processed * 17 + events.size();
    }
};
} // namespace
/**
 * @brief Drive a paced synthetic workload until signalled or the tick limit is reached.
 *
 * @param argc Argument count including executable name.
 * @param argv Pairs of option names and integer values.
 * @return Zero on success, nonzero on invalid setup.
 */
int main(int argc, char** argv)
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
    signal(SIGINT, [](int) { g_stopping = 1; });
    signal(SIGTERM, [](int) { g_stopping = 1; });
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
    while (!g_stopping && (!ticks || i < uint64_t(ticks)))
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
        next += microseconds(kPeriod);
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
catch (const exception& e)
{
    fprintf(stderr, "%s\n", e.what());
    return 1;
}
