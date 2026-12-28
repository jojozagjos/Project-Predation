#pragma once

#include "Game/Items/Inventory.h"
#include "Game/Items/ItemDatabase.h"

#include <string>
#include <vector>

namespace pred
{
// What one person draws at the ship's loadout locker
struct LoadoutPick
{
    ItemId item = kInvalidItem;
    int count = 0;
};
using Loadout = std::vector<LoadoutPick>;

namespace Loadouts
{
// Where a kit comes from: the locker, so many of each; a campaign's armoury, as many as are aboard; or anything at all
enum class Source : uint8_t
{
    Locker,
    Armoury,
    Everything
};
// Everything the locker issues, in items.json's order
std::vector<ItemId> Issued(const ItemDatabase& items, Source source = Source::Locker);

// How many slots a kit takes
int SlotsFor(const ItemDatabase& items, const Loadout& kit);

// Made into something that could be drawn
Loadout Clamp(const ItemDatabase& items, const Loadout& kit, int slots, Source source = Source::Locker);

// The slots taken up by what did not come from the locker, which stays when a kit is drawn
int KeptSlots(const ItemDatabase& items, const Inventory& inventory, Source source = Source::Locker);

// Hands back everything that came from the locker and takes `kit` instead
Loadout Draw(const ItemDatabase& items, Inventory& inventory, const Loadout& kit, Source source = Source::Locker);

// As text, for remembering between games
std::string ToText(const ItemDatabase& items, const Loadout& kit);
Loadout FromText(const ItemDatabase& items, const std::string& text);

} // namespace Loadouts

} // namespace pred
