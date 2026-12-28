#include "Game/Items/Loadout.h"

#include <algorithm>
#include <cstdlib>

namespace pred
{
namespace Loadouts
{
namespace
{
bool IsIssued(const ItemDatabase& items, ItemId item, Source source)
{
    const ItemDefinition* definition = items.Get(item);
    return definition != nullptr && (definition->loadoutMax > 0 || source == Source::Everything);
}

} // namespace

std::vector<ItemId> Issued(const ItemDatabase& items, Source source)
{
    std::vector<ItemId> issued;
    for (const ItemDefinition& definition : items.All())
    {
        if (definition.id != kInvalidItem && IsIssued(items, definition.id, source))
        {
            issued.push_back(definition.id);
        }
    }
    return issued;
}

std::string ToText(const ItemDatabase& items, const Loadout& kit)
{
    std::string text;
    for (const LoadoutPick& pick : kit)
    {
        if (const ItemDefinition* definition = items.Get(pick.item); definition != nullptr && pick.count > 0)
        {
            text += (text.empty() ? "" : ",") + definition->key + ":" + std::to_string(pick.count);
        }
    }
    return text;
}

Loadout FromText(const ItemDatabase& items, const std::string& text)
{
    Loadout kit;
    size_t at = 0;
    while (at < text.size())
    {
        const size_t comma = text.find(',', at);
        const std::string part = text.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
        const size_t colon = part.find(':');
        if (colon != std::string::npos)
        {
            const ItemId item = items.IdOf(part.substr(0, colon));
            const int count = std::atoi(part.c_str() + colon + 1);
            if (item != kInvalidItem && count > 0)
            {
                kit.push_back({item, count});
            }
        }
        if (comma == std::string::npos)
        {
            break;
        }
        at = comma + 1;
    }
    return kit;
}

} // namespace Loadouts

} // namespace pred
