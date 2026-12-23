#include "Engine/Core/Background.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace pred
{
Background::Background(bool on) : m_on(on)
{
    if (m_on)
    {
        m_before = GetThreadPriority(GetCurrentThread());
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    }
}

Background::~Background()
{
    if (m_on)
    {
        SetThreadPriority(GetCurrentThread(), m_before);
    }
}

bool Background::On()
{
    return GetThreadPriority(GetCurrentThread()) == THREAD_PRIORITY_BELOW_NORMAL;
}

} // namespace pred
