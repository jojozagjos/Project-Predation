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
// Everything the locker issues, in items.json's order
std::vector<ItemId> Issued(const ItemDatabase& items);

// How many slots a kit takes
int SlotsFor(const ItemDatabase& items, const Loadout& kit);

// Made into something that could be drawn
Loadout Clamp(const ItemDatabase& items, const Loadout& kit, int slots, bool capped = true);

// The slots taken up by what did not come from the locker, which stays when a kit is drawn
int KeptSlots(const ItemDatabase& items, const Inventory& inventory);

// Hands back everything that came from the locker and takes `kit` instead
Loadout Draw(const ItemDatabase& items, Inventory& inventory, const Loadout& kit, bool capped = true);

// As text, for remembering between games
std::string ToText(const ItemDatabase& items, const Loadout& kit);
Loadout FromText(const ItemDatabase& items, const std::string& text);

} // namespace Loadouts

} // namespace pred
