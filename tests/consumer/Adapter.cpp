/** @file
 * @brief Verify that the installed adapter brings in the recorder dependency.
 */

#include <tickscope/TickStream.h>

/// @return Zero if a statistics frame can be serialized through the adapter.
int main()
{
    TS_THREAD(0, "Adapter");
    TS_BEGIN(1, tickscope::Mode::eStatistics, 0);
    TS_COUNTER("Delivered", 1);
    TS_END();
    const auto* frame = tickscope::front();
    const bool valid = frame && tickscope::encode(*frame).find("Delivered") != std::string::npos;
    tickscope::pop();
    return valid ? 0 : 1;
}
