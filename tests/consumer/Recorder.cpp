/** @file
 * @brief Verify the installed core on its own, without the Linux adapter.
 */

#include <tickscope/TickScope.h>
#if __has_include("Local.h") || __has_include("Page.h")
#error "An internal directory escaped into the public search path"
#endif

/// @return Zero if the tick and scope survive a complete publication cycle.
int main()
{
    TS_THREAD(0, "Consumer");
    TS_BEGIN(7, tickscope::Mode::eDetail, 1);
    {
        TS_SCOPE(1, "Published scope");
    }
    TS_END();
    const auto* frame = tickscope::front();
    const bool valid = frame && frame->tick == 7 && frame->lanes[0].count == 1;
    tickscope::pop();
    return valid ? 0 : 1;
}
