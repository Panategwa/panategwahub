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

// Recipe helpers: any item of the same family counts (Flint and Mossy Rock
// count as Rock, Twig and Branch count as Stick, Fern/Flower/Herb count as Plant).
int CountResource(const Inventory& inventory, ItemType ingredient);
bool RemoveResource(Inventory& inventory, ItemType ingredient, int amount);