/** @file
 * @brief Internal socket and line framing helpers. No installed header includes this file.
 */

#pragma once
#include <arpa/inet.h>
#include <charconv>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdexcept>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

/// Linux loopback utilities shared only by the adapter and viewer.
namespace local
{
/**
 * @brief Parse a complete decimal integer.
 *
 * @param s Input without surrounding whitespace.
 * @param fallback Sentinel for malformed input or overflow.
 * @return Decoded value or fallback.
 */
inline int number(const std::string& s, int fallback = -1)
{
    int x;
    auto r = std::from_chars(s.data(), s.data() + s.size(), x);
    return r.ec == std::errc() && r.ptr == s.data() + s.size() ? x : fallback;
}

/**
 * @brief Construct a loopback-only socket address.
 *
 * @param port Host-order port in the range 1024 through 65535.
 * @return IPv4 address ready for bind or connect.
 * @throws std::runtime_error On invalid port.
 */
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

/**
 * @brief Bind a local TCP listener.
 *
 * @param port Requested loopback port.
 * @return Owned descriptor. The caller must close it.
 * @throws std::runtime_error When binding or listening fails.
 */
inline int listenOn(int port)
{
    auto a = addr(port);
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0), yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    if (bind(fd, (sockaddr*)&a, sizeof(a)) || listen(fd, 16))
    {
        close(fd);
        throw std::runtime_error("Cannot bind localhost:" + std::to_string(port));
    }
    return fd;
}

/**
 * @brief Request low-latency delivery and 300 ms per-operation timeouts.
 *
 * @param fd Borrowed connected socket.
 */
inline void configure(int fd)
{
    timeval timeout{0, 300000};
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));
    int yes = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
}

/**
 * @brief Write a complete message across partial sends.
 *
 * @param fd Borrowed connected socket.
 * @param s Encoded bytes.
 * @return False if a write failed. The peer may have received a prefix.
 */
inline bool sendAll(int fd, const std::string& s)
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

/**
 * @brief Poll for input or disconnect.
 *
 * @param fd Borrowed socket.
 * @param ms Maximum wait in milliseconds. Zero polls once.
 * @return True for any reported socket event, including hangup.
 */
inline bool ready(int fd, int ms)
{
    pollfd p{fd, POLLIN, 0};
    return poll(&p, 1, ms) > 0;
}

/**
 * @brief Append one received chunk and check the accumulated size.
 *
 * @param fd Borrowed stream descriptor.
 * @param in Buffer retaining partial messages.
 * @param cap Maximum permitted total bytes.
 * @return False on disconnect, read failure or size violation. Discard the buffer then.
 */
inline bool readSome(int fd, std::string& in, size_t cap)
{
    char buf[16384];
    auto n = recv(fd, buf, sizeof(buf), 0);
    if (n <= 0)
        return false;
    in.append(buf, n);
    return in.size() <= cap;
}

/**
 * @brief Remove one newline-terminated command.
 *
 * @param in Pending bytes, retaining the incomplete suffix.
 * @param out Destination without newline, unchanged on failure.
 * @return True only when a complete record was consumed.
 */
inline bool line(std::string& in, std::string& out)
{
    auto p = in.find('\n');
    if (p == std::string::npos)
        return false;
    out = in.substr(0, p);
    in.erase(0, p + 1);
    return true;
}
} // namespace local
