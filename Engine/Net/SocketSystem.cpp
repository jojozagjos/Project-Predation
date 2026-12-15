#include "Engine/Net/SocketSystem.h"

#if defined(_WIN32)
#    include <winsock2.h>
#endif

namespace pred
{
namespace
{
// Not atomic
int g_users = 0;
} // namespace

bool SocketSystem::Acquire()
{
#if defined(_WIN32)
    if (g_users++ == 0)
    {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0)
        {
            --g_users;
            return false;
        }
    }
#else
    ++g_users;
#endif
    return true;
}

void SocketSystem::Release()
{
    if (g_users > 0 && --g_users == 0)
    {
#if defined(_WIN32)
        WSACleanup();
#endif
    }
}

} // namespace pred
