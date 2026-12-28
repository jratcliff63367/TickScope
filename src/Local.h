#pragma once
#include <arpa/inet.h>
#include <charconv>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

namespace local
{
inline int number(const std::string &s, int fallback = -1)
{
    int x;
    auto r = std::from_chars(s.data(), s.data() + s.size(), x);
    return r.ec == std::errc() && r.ptr == s.data() + s.size() ? x : fallback;
}
inline sockaddr_in addr(int port)
{
    if (port < 1024 || port > 65535)
        throw std::runtime_error("Port must be 1024..65535");
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return a;
}
inline int listenOn(int port)
{
    auto a = addr(port);
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0), yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    if (bind(fd, (sockaddr *)&a, sizeof(a)) || listen(fd, 16))
    {
        close(fd);
        throw std::runtime_error("Cannot bind localhost:" + std::to_string(port));
    }
    return fd;
}
inline void configure(int fd)
{
    timeval timeout{0, 300000};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    int yes = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
}
inline bool sendAll(int fd, const std::string &s)
{
    size_t done = 0;
    while (done < s.size())
    {
        auto n = send(fd, s.data() + done, s.size() - done, MSG_NOSIGNAL);
        if (n <= 0)
            return false;
        done += n;
    }
    return true;
}
inline bool ready(int fd, int ms)
{
    pollfd p{fd, POLLIN, 0};
    return poll(&p, 1, ms) > 0;
}
inline bool readSome(int fd, std::string &in, size_t cap)
{
    char buf[16384];
    auto n = recv(fd, buf, sizeof(buf), 0);
    if (n <= 0)
        return false;
    in.append(buf, n);
    return in.size() <= cap;
}
inline bool line(std::string &in, std::string &out)
{
    auto p = in.find('\n');
    if (p == std::string::npos)
        return false;
    out = in.substr(0, p);
    in.erase(0, p + 1);
    return true;
}
} // namespace local
