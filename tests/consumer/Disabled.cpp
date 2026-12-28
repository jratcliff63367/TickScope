/** @file
 * @brief Prove that header-only clients neither evaluate arguments nor need a library.
 */

#include <tickscope/TickScope.h>

/// @return Zero if the disabled instrumentation never touched the counter.
int main()
{
    int calls = 0;
    TS_COUNTER("Disabled", ++calls);
    return calls;
}
