/** @file
 * @brief Optional Linux adapter for a single loopback reader.
 */
#pragma once
#include "TickScope.h"
#include <string>

namespace tickscope
{
/// Caller-owned control endpoint. Both callbacks run on the collector thread and must not throw.
struct Transport
{
    /**
     * @brief Apply a newline-delimited control message.
     *
     * @param line Borrowed command without its newline. Copy before returning if queued.
     */
    virtual void command(const std::string& line) = 0;

    /** @return A complete JSON object describing application state, safe to read during recording. */
    virtual std::string status() const = 0;

    /// Destroy only after the associated Stream has been released.
    virtual ~Transport() = default;
};

/// Exclusive consumer of the frame queue. Disconnected frames are drained without being sent.
class Stream
{
public:
    /**
     * @brief Bind the listener and start consuming frames in a background thread.
     *
     * @param port Free loopback TCP port from 1024 to 65535.
     * @param transport Caller-owned callbacks, valid through release().
     * @return Owned stream. Invoke release() exactly once from outside the callbacks.
     * @throws std::runtime_error If the port is invalid, binding fails or the worker cannot start.
     */
    static Stream* create(int port, Transport& transport);

    /// Stop collection, join the worker and destroy this object. Pending frames may remain unread.
    virtual void release() = 0;

protected:
    /// Only the implementation can destroy the stream.
    virtual ~Stream() = default;
};

/**
 * @brief Convert one complete frame to a viewer JSON object. Times truncate to microseconds.
 *
 * @param frame Borrowed snapshot that must remain valid during serialization.
 * @return Owned JSON text without a newline. Labels are limited to 96 printable ASCII bytes.
 */
std::string encode(const Frame& frame);
} // namespace tickscope
