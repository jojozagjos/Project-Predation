#pragma once

#include "Game/Items/ItemDatabase.h"

#include <cstdint>
#include <vector>

namespace pred
{
// Slot-based, with no weight simulation, per the design
class Inventory
{
public:
    struct Slot
    {
        ItemId item = kInvalidItem;
        int count = 0;
        // What state this particular one is in, for things that have any
        int rounds = -1;
        int reserve = -1;
        int side = -1; // rounds held on the gun itself

        bool IsEmpty() const { return item == kInvalidItem || count <= 0; }
    };

    explicit Inventory(int slotCount = 6);

    // Made bigger or smaller, keeping what is in it
    void Resize(int slotCount);
    int SlotCount() const { return static_cast<int>(m_slots.size()); }
    const Slot& At(int index) const { return m_slots[static_cast<size_t>(index)]; }

    // Returns how many were actually stored, filling existing stacks before opening a new slot
    int Add(const ItemDatabase& database, ItemId item, int count = 1, int rounds = -1,
            int reserve = -1, int side = -1);
    // Into that slot as it is; false if there is no such slot or something is in it
    bool Put(int index, const Slot& what);
    // Writes the state of what is in a slot back into it
    void SetSlotAmmo(int index, int rounds, int reserve, int side = -1);
    bool CanAdd(const ItemDatabase& database, ItemId item, int count = 1) const;

    // Removes up to `count` from a slot
    int RemoveFromSlot(int index, int count = 1);
    int CountOf(ItemId item) const;
    bool IsFull(const ItemDatabase& database) const;
    // The slot holding something carried in both hands (ItemDefinition::twoHanded), or kNoSlot
    int TwoHandedSlot(const ItemDatabase& database) const;

    void Clear();

    // Dragging one slot onto another
    bool Move(const ItemDatabase& database, int from, int to);

    // Nothing in the hands
    static constexpr int kNoSlot = -1;

    int SelectedSlot() const { return m_selected; }
    void SelectSlot(int index);
    void SelectNext(int direction);
    // Empty when nothing is selected
    const Slot& Selected() const;

private:
    std::vector<Slot> m_slots;
    int m_selected = 0;
};

} // namespace pred
