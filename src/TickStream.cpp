/** @file
 * @brief Linux collector and JSON serialization outside the capture path.
 */

#include <tickscope/TickStream.h>
#include "Local.h"
#include <atomic>
#include <chrono>
#include <thread>
using namespace std;

namespace tickscope
{
namespace
{
/**
 * @brief Append a bounded ASCII JSON label.
 *
 * @param out Destination extended in place.
 * @param s Borrowed label or null for an empty label.
 */
void quote(string& out, const char* s)
{
    out += '"';
    for (unsigned i = 0; s && s[i] && i < 96; ++i)
    {
        unsigned char c = s[i];
        if (c == '"' || c == '\\')
            out += '\\';
        out += c >= 32 && c < 127 ? char(c) : '?';
    }
    out += '"';
}

/// One Linux listener and a dedicated recorder consumer.
class Server final : public Stream
{
public:
    /**
     * @brief Bind before starting the collector.
     *
     * @param port Local TCP port.
     * @param cb Callbacks that outlive the worker.
     */
    Server(int port, Transport& cb) : m_app(cb), m_listener(local::listenOn(port)), m_worker(&Server::_run, this) {}

    /// Stop and join the consumer before deleting this instance.
    void release() override
    {
        m_stop = true;
        m_worker.join();
        close(m_listener);
        delete this;
    }

private:
    /// Process controls and drain batches even without a connected viewer.
    void _run()
    {
        int peer = -1;
        string input, msg;
        using Clock = chrono::steady_clock;
        auto next = Clock::now();
        uint64_t discarded = 0;
        while (!m_stop)
        {
            if (peer < 0 && local::ready(m_listener, 0))
            {
                peer = accept(m_listener, nullptr, nullptr);
                if (peer >= 0)
                {
                    local::configure(peer);
                    input.clear();
                    next = Clock::now();
                }
            }
            bool ok = true;
            if (peer >= 0 && local::ready(peer, 0))
            {
                ok = local::readSome(peer, input, 4096);
                while (ok && local::line(input, msg))
                    m_app.command(msg);
            }
            if (peer >= 0 && ok && Clock::now() >= next)
            {
                ok = local::sendAll(peer, "{\"status\":" + m_app.status() + ",\"lost\":" + to_string(droppedFrames()) +
                                              ",\"unobserved\":" + to_string(discarded) + "}\n");
                next = Clock::now() + chrono::milliseconds(200);
            }
            for (int batch = 0; batch < 16 && ok; ++batch)
            {
                auto f = front();
                if (!f)
                    break;
                if (peer >= 0)
                    ok = local::sendAll(peer, encode(*f) + "\n");
                else
                    ++discarded;
                pop();
            }
            if (!ok)
            {
                close(peer);
                peer = -1;
            }
            this_thread::sleep_for(chrono::milliseconds(2));
        }
        if (peer >= 0)
            close(peer);
    }

    Transport& m_app;           ///< Application callbacks borrowed until the worker joins.
    int m_listener;             ///< Owned socket closed by release after the last accept.
    atomic<bool> m_stop{false}; ///< Shutdown signal observed between collector batches.
    std::thread m_worker;       ///< Exclusive ring consumer, initialized after all state it reads.
};
} // namespace

Stream* Stream::create(int port, Transport& transport)
{
    return new Server(port, transport);
}

std::string encode(const Frame& frame)
{
    string out = "{\"tick\":" + to_string(frame.tick) + ",\"start\":" + to_string(frame.startNs / 1000) +
                 ",\"us\":" + to_string(frame.durationNs / 1000) + ",\"mode\":" + to_string(int(frame.mode)) +
                 ",\"mask\":" + to_string(frame.mask) + ",\"lanes\":[";
    unsigned lost = 0;
    bool comma = false;
    for (auto& lane : frame.lanes)
    {
        lost += lane.lost;
        if (!lane.count)
            continue;
        if (comma)
            out += ',';
        comma = true;
        out += "[";
        quote(out, lane.name);
        out += ",[";
        for (unsigned i = 0; i < lane.count; i++)
        {
            auto& e = lane.events[i];
            if (i)
                out += ',';
            out += "[" + to_string(int(e.kind)) + ",";
            quote(out, e.name);
            out += "," + to_string(e.startNs / 1000) + "," + to_string(e.durationNs / 1000) + "," + to_string(e.depth) +
                   "," + to_string(e.category) + "," + to_string(e.value) + "]";
        }
        out += "]]";
    }
    return out + "],\"overflow\":" + to_string(lost) + "}";
}
} // namespace tickscope
