#pragma once

#if defined(_M_X64) || defined(__x86_64__)
#include <immintrin.h>
#endif

namespace pred
{
// On this thread, numbers too small to matter taken as nothing: worked with as they are, each costs a hundred times over
inline void FlushDenormals()
{
#if defined(_M_X64) || defined(__x86_64__)
    _mm_setcsr(_mm_getcsr() | 0x8040u);
#endif
}

} // namespace pred
