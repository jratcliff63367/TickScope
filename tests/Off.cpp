#undef TICKSCOPE_ENABLED
#define TICKSCOPE_ENABLED 0
#include "TickScope.h"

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
