#pragma once

#include "Engine/Debug/Console.h"

#include <string>
#include <vector>

namespace pred
{
// What could be typed next to spawn_creature after the words already there, the command itself the first of them
std::vector<Console::CommandInfo> SpawnWords(const std::vector<std::string>& typed);
} // namespace pred
