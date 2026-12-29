/** @file
 * @brief Translation unit built without recorder calls.
 */

#undef TICKSCOPE_ENABLED
/// Force disabled instrumentation in this translation unit.
#define TICKSCOPE_ENABLED 0
#include <tickscope/TickScope.h>

/**
 * @brief Check that disabled macros discard argument side effects.
 *
 * @return True when no test expression ran.
 */
bool compiledOut()
{
    int n = 0;
    TS_THREAD(++n, ++n);
    TS_BEGIN(++n, ++n, ++n);
    TS_SCOPE(++n, ++n);
    TS_COUNTER(++n, ++n);
    TS_MARK(++n, ++n);
    TS_END();
    return n == 0;
}
