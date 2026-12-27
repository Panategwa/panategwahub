#include "inventory.h"

// Maximum number of items that fit in one slot.
static const int MAX_STACK = 64;

static int FindEmptySlot(const Inventory& inventory)
{
    for (int i = 0; i < Inventory::SLOT_COUNT; i++)
    {
        if (inventory.slots[i].type == ItemType::Empty || inventory.slots[i].count <= 0)
        {
            return i;
        }
    }

    return -1;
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

// Adds items to the first matching stack with room, then to empty slots.
bool TryAddItem(Inventory& inventory, ItemType type, int amount)
{
    if (amount <= 0 || type == ItemType::Empty)
        return false;

    bool addedAny = false;
    while (amount > 0)
    {
        int stackIndex = -1;
        for (int i = 0; i < Inventory::SLOT_COUNT; i++)
        {
            if (inventory.slots[i].type == type &&
                inventory.slots[i].count > 0 &&
                inventory.slots[i].count < MAX_STACK)
            {
                stackIndex = i;
                break;
            }
        }

        if (stackIndex >= 0)
        {
            int room = MAX_STACK - inventory.slots[stackIndex].count;
            int add = amount < room ? amount : room;
            inventory.slots[stackIndex].count += add;
            amount -= add;
            addedAny = true;
            continue;
        }

        int emptyIndex = FindEmptySlot(inventory);
        if (emptyIndex >= 0)
        {
            int add = amount < MAX_STACK ? amount : MAX_STACK;
            inventory.slots[emptyIndex].type = type;
            inventory.slots[emptyIndex].count = add;
            amount -= add;
            addedAny = true;
            continue;
        }

        break;
    }

    return addedAny;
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
