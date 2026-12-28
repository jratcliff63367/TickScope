#include "Local.h"
#include "Page.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <deque>
#include <mutex>
#include <thread>
using namespace std;
namespace
{
volatile sig_atomic_t stopping = 0;
struct Hub
{
    mutex lock;
    deque<string> history, commands;
    size_t bytes = 0;
    int session = 0, sequence = 0;
    string status = "{}";
    bool online = false;
    void save(string msg)
    {
        lock_guard<mutex> guard(lock);
        if (msg.rfind("{\"status\":", 0) == 0)
        {
            status = move(msg);
            online = true;
            return;
        }
        if (msg.rfind("{\"tick\":", 0) != 0)
            return;
        ++sequence;
        bytes += msg.size();
        history.push_back(move(msg));
        while (history.size() > 1800 || bytes > 64 * 1024 * 1024)
        {
            bytes -= history.front().size();
            history.pop_front();
        }
    }
    void consume(int fd)
    {
        local::configure(fd);
        {
            lock_guard<mutex> guard(lock);
            ++session;
            history.clear();
            commands.clear();
            status = "{}";
            sequence = 0;
            bytes = 0;
        }
        string in, line;
        while (!stopping)
        {
            deque<string> pending;
            {
                lock_guard<mutex> guard(lock);
                commands.swap(pending);
            }
            for (auto &s : pending)
                if (!local::sendAll(fd, s + "\n"))
                    return;
            if (!local::ready(fd, 25))
                continue;
            if (!local::readSome(fd, in, 2097152))
                return;
            while (local::line(in, line))
                save(move(line));
        }
    }
    void run(int port)
    {
        auto address = local::addr(port);
        while (!stopping)
        {
            int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
            if (fd >= 0)
            {
                local::configure(fd);
                if (connect(fd, (sockaddr *)&address, sizeof(address)) == 0)
                    consume(fd);
                close(fd);
            }
            {
                lock_guard<mutex> guard(lock);
                online = false;
            }
            this_thread::sleep_for(chrono::milliseconds(400));
        }
    }
    string batch(int id, int cursor)
    {
        lock_guard<mutex> guard(lock);
        if (session != id)
            cursor = 0;
        int first = sequence - int(history.size()), begin = max(first, min(cursor, sequence)), end = begin;
        string body;
        while (end < sequence && end < begin + 120 && body.size() < 1024 * 1024)
        {
            if (end > begin)
                body += ',';
            body += history[end - first];
            ++end;
        }
        return "{\"session\":" + to_string(session) + ",\"online\":" + to_string(online) +
               ",\"cursor\":" + to_string(end) + ",\"skipped\":" + to_string(max(0, begin - cursor)) +
               ",\"more\":" + to_string(end < sequence) + ",\"info\":" + status + ",\"frames\":[" + body + "]}";
    }
};
void handle(Hub &hub, int fd, int port, int source)
{
    local::configure(fd);
    string input;
    while (input.find("\r\n\r\n") == string::npos)
        if (!local::readSome(fd, input, 8192))
            return;
    auto first = input.find(' '), last = input.find(' ', first + 1);
    if (first == string::npos || last == string::npos)
        return;
    string method = input.substr(0, first), path = input.substr(first + 1, last - first - 1);
    input.resize(input.find("\r\n\r\n") + 2);
    string host;
    for (string h : {"localhost", "127.0.0.1"})
    {
        h += ":" + to_string(port);
        if (input.find("\r\nHost: " + h + "\r\n") != string::npos)
            host = h;
    }
    if (host.empty())
        return;
    string body, type = "application/json", code = "200 OK";
    int session = 0, cursor = 0;
    if (method == "GET" && path == "/")
    {
        body = Page;
        type = "text/html; charset=utf-8";
        auto pos = body.find("SOURCE_PORT");
        if (pos != string::npos)
            body.replace(pos, 11, to_string(source));
    }
    else if (method == "GET" && sscanf(path.c_str(), "/frames/%8d/%8d", &session, &cursor) == 2 && cursor >= 0)
        body = hub.batch(session, cursor);
    else if (method == "POST" && path.rfind("/control/", 0) == 0 &&
             input.find("\r\nOrigin: http://" + host + "\r\n") != string::npos)
    {
        auto slash = path.find('/', 9);
        string key = path.substr(9, slash - 9);
        int v = local::number(path.substr(slash + 1));
        if (slash == string::npos || key.empty() || key.size() > 24 ||
            key.find_first_not_of("abcdefghijklmnopqrstuvwxyz") != string::npos || v < 0)
            return;
        lock_guard<mutex> guard(hub.lock);
        if (hub.online && hub.commands.size() < 64)
            hub.commands.push_back(key + " " + to_string(v));
        else
            code = "409 Conflict";
        body = "{}";
    }
    else
    {
        code = "404 Not Found";
        body = "{}";
    }
    local::sendAll(fd, "HTTP/1.1 " + code +
                           "\r\nConnection: close\r\nCache-Control: no-store\r\nX-Frame-Options: "
                           "DENY\r\nContent-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; "
                           "style-src 'unsafe-inline'; connect-src 'self'; base-uri 'none'\r\nContent-Type: " +
                           type + "\r\nContent-Length: " + to_string(body.size()) + "\r\n\r\n" + body);
}
} // namespace
int main(int argc, char **argv)
try
{
    int source = 9140, port = 9141;
    for (int i = 1; i < argc; i += 2)
    {
        if (i + 1 >= argc)
            throw invalid_argument("expected --option value");
        string k = argv[i];
        if (k == "--connect")
            source = local::number(argv[i + 1]);
        else if (k == "--port")
            port = local::number(argv[i + 1]);
        else
            throw invalid_argument("unknown option");
    }
    local::addr(source);
    if (port == source)
        throw invalid_argument("Use two different ports");
    signal(SIGINT, [](int) { stopping = 1; });
    signal(SIGTERM, [](int) { stopping = 1; });
    int listener = local::listenOn(port);
    fprintf(stderr, "TickScope • http://localhost:%d • source localhost:%d\n", port, source);
    Hub hub;
    thread receiver(&Hub::run, &hub, source);
    while (!stopping)
    {
        if (!local::ready(listener, 100))
            continue;
        int fd = accept(listener, nullptr, nullptr);
        if (fd >= 0)
        {
            handle(hub, fd, port, source);
            close(fd);
        }
    }
    close(listener);
    receiver.join();
    return 0;
}
catch (const exception &e)
{
    fprintf(stderr, "%s\n", e.what());
    return 1;
}
