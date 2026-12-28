#pragma once
#include "TickScope.h"
#include <string>
namespace tickscope
{
// Both callbacks run on the collector thread. Return a JSON object for status.
struct Transport
{
    virtual void command(const std::string &line) = 0;
    virtual std::string status() const = 0;
    virtual ~Transport() = default;
};
class Stream
{
  public:
    static Stream *create(int port, Transport &transport);
    virtual void release() = 0;

  protected:
    virtual ~Stream() = default;
};
std::string encode(const Frame &frame);
} // namespace tickscope
