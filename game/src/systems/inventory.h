#pragma once
#include "game.h"

void InitInventory(Inventory& inventory);
bool TryAddRock(Inventory& inventory, int amount = 1);
bool TryAddStick(Inventory& inventory, int amount = 1);
bool TryAddPlant(Inventory& inventory, int amount = 1);
bool TryAddItem(Inventory& inventory, ItemType type, int amount);
// True when the bag has at least amount empty slots.
bool InventoryHasRoom(const Inventory& inventory, int amount);
int CountItem(const Inventory& inventory, ItemType type);
bool RemoveItem(Inventory& inventory, ItemType type, int amount);