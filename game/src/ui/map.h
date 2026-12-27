#pragma once
#include "raylib.h"
#include "../systems/game.h"

// Draws the 2D world map overlay (opened with M). Only explored cells are
// shown, with terrain colors, water, and the rocks, sticks and plants that are
// in explored cells. The player's position is marked on top.
void DrawMapOverlay(const Game& game, int screenWidth, int screenHeight);
