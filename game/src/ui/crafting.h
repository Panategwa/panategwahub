#pragma once
#include "../systems/game.h"

// C crafting panel. Drawn while game.craftingOpen is true (world is on hold).
void DrawCraftingOverlay(Game& game, int screenWidth, int screenHeight);
