#pragma once

#include <nlohmann/json.hpp>

#include <initializer_list>
#include <string>
#include <vector>

namespace pred
{
// A data file as a person would write it
std::string JsonText(const nlohmann::json& value, int decimals = 4);

// The keys of an object that are not among `known`
std::vector<std::string> UnknownKeys(const nlohmann::json& object, std::initializer_list<const char*> known);

} // namespace pred
