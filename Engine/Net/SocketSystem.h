#pragma once

namespace pred
{
// Winsock has to be started once per process and stopped when the last user is done with it
class SocketSystem
{
public:
    // False when Winsock could not be started at all
    static bool Acquire();
    static void Release();
};

} // namespace pred
