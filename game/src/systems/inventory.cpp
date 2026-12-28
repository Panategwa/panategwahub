#include "inventory.h"

static bool IsSlotEmpty(const ItemStack& slot)
{
    return slot.type == ItemType::Empty || slot.count <= 0;
}

void InitInventory(Inventory& inventory)
{
    for (int i = 0; i < Inventory::SLOT_COUNT; i++)
    {
        inventory.slots[i].type = ItemType::Empty;
        inventory.slots[i].count = 0;
    }

    inventory.heldItem.type = ItemType::Empty;
    inventory.heldItem.count = 0;
    inventory.isHolding = false;

    inventory.selectedHotbar = 0;
    inventory.storageOpen = false;
    inventory.selectedItemPanelOpen = false;
    inventory.selectedSlot = -1;
}

// Items do not stack: each item uses one empty slot. Adds nothing and
// returns false when there are not enough empty slots for all items.
bool TryAddItem(Inventory& inventory, ItemType type, int amount)
{
    if (amount <= 0 || type == ItemType::Empty)
        return false;

    int emptyCount = 0;
    for (int i = 0; i < Inventory::SLOT_COUNT; i++)
    {
        if (IsSlotEmpty(inventory.slots[i]))
            emptyCount++;
    }
    if (emptyCount < amount)
        return false;

    int remaining = amount;
    for (int i = 0; i < Inventory::SLOT_COUNT && remaining > 0; i++)
    {
        if (IsSlotEmpty(inventory.slots[i]))
        {
            inventory.slots[i].type = type;
            inventory.slots[i].count = 1;
            remaining--;
        }
    }

    return true;
}

bool InventoryHasRoom(const Inventory& inventory, int amount)
{
    if (amount <= 0)
        return true;
    int emptyCount = 0;
    for (int i = 0; i < Inventory::SLOT_COUNT; i++)
    {
        if (IsSlotEmpty(inventory.slots[i]))
            emptyCount++;
    }
    return emptyCount >= amount;
}

bool TryAddRock(Inventory& inventory, int amount)
{
    return TryAddItem(inventory, ItemType::Rock, amount);
}

bool TryAddStick(Inventory& inventory, int amount)
{
    return TryAddItem(inventory, ItemType::Stick, amount);
}

bool TryAddPlant(Inventory& inventory, int amount)
{
    return TryAddItem(inventory, ItemType::Plant, amount);
}

int CountItem(const Inventory& inventory, ItemType type)
{
    int total = 0;
    for (int i = 0; i < Inventory::SLOT_COUNT; i++)
    {
        if (inventory.slots[i].type == type && inventory.slots[i].count > 0)
            total += inventory.slots[i].count;
    }
    return total;
}

static bool MatchesResource(ItemType item, ItemType ingredient)
{
    if (item == ingredient)
        return true;
    ItemFamily family = GetItemFamily(item);
    if (ingredient == ItemType::Rock && family == ItemFamily::Rock) return true;
    if (ingredient == ItemType::Stick && family == ItemFamily::Stick) return true;
    if (ingredient == ItemType::Plant && family == ItemFamily::Plant) return true;
    return false;
}

int CountResource(const Inventory& inventory, ItemType ingredient)
{
    int total = 0;
    for (int i = 0; i < Inventory::SLOT_COUNT; i++)
    {
        const ItemStack& slot = inventory.slots[i];
        if (slot.count > 0 && MatchesResource(slot.type, ingredient))
            total += slot.count;
    }
    return total;
}

// Removes items of the same family. Uses the exact type first, then the other
// types of the family (a recipe that needs Rock can use Flint).
bool RemoveResource(Inventory& inventory, ItemType ingredient, int amount)
{
    if (amount <= 0 || ingredient == ItemType::Empty)
        return false;
    if (CountResource(inventory, ingredient) < amount)
        return false;

    for (int pass = 0; pass < 2 && amount > 0; pass++)
    {
        for (int i = 0; i < Inventory::SLOT_COUNT && amount > 0; i++)
        {
            ItemStack& slot = inventory.slots[i];
            if (slot.count <= 0 || !MatchesResource(slot.type, ingredient))
                continue;
            if (pass == 0 && slot.type != ingredient)
                continue;
            int take = amount < slot.count ? amount : slot.count;
            slot.count -= take;
            amount -= take;
            if (slot.count <= 0)
            {
                slot.type = ItemType::Empty;
                slot.count = 0;
            }
        }
    }
    return true;
}

// Removes items from any stack of that type. Returns false (and removes
// nothing) when there are not enough items.
bool RemoveItem(Inventory& inventory, ItemType type, int amount)
{
    if (amount <= 0 || type == ItemType::Empty)
        return false;
    if (CountItem(inventory, type) < amount)
        return false;

    for (int i = 0; i < Inventory::SLOT_COUNT && amount > 0; i++)
    {
        ItemStack& slot = inventory.slots[i];
        if (slot.type != type || slot.count <= 0)
            continue;
        int take = amount < slot.count ? amount : slot.count;
        slot.count -= take;
        amount -= take;
        if (slot.count <= 0)
        {
            slot.type = ItemType::Empty;
            slot.count = 0;
        }
    }
    return true;
}
