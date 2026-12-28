#pragma once
#include "raylib.h"
#include "game.h"

// Day/night cycle and sky bodies.
//   - One day is 33 real minutes (1980 seconds).
//   - The small moon goes around the sky every 17 days.
//   - The big moon goes around the sky every 46 days.
namespace Sky
{
    constexpr float DayLength = 33.0f * 60.0f;
    constexpr float SmallMoonDays = 17.0f;
    constexpr float BigMoonDays = 46.0f;
    constexpr float StartTime = DayLength * (8.0f / 24.0f); // new worlds start at 08:00

    // Sky color behind the 3D world (night blue, day blue, warm at dawn and dusk).
    Color BackgroundColor(double worldTime);

    // Draws the night tint, stars, sun and the two moons. Call in 2D right after
    // EndMode3D and before the HUD, so the HUD stays bright.
    void Draw(const Player& player, double worldTime, int screenWidth, int screenHeight);

    // Writes the clock text, for example "Day 3  14:05".
    void FormatClock(double worldTime, char* out, int outSize);
}
