#pragma once
#include "../systems/game.h"

// Full-screen Settings overlay (controls, volume, mouse, host options).
// Works over the main menu and over the pause menu. Click Done or press Esc
// to close (game.settingsOpen becomes false).
void DrawSettingsOverlay(Game& game, int screenWidth, int screenHeight);

// True while the player is choosing a new key/button for a control. Esc then
// cancels the key capture, so the caller must not treat Esc as "close".
bool SettingsCapturingInput();
