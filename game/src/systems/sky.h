#pragma once
#include "raylib.h"
#include "game.h"

// Day/night cycle and sky bodies.
//   - One day is 33 real minutes (1980 seconds).
//   - The small moon goes around the sky every 17 days.
//   - The big moon goes around the sky every 46 days.
//   - The sun and both moons are 3D spheres placed very far from the camera.
//     Each one is only drawn when it is in the player's view.
namespace Sky
{
    constexpr float DayLength = 33.0f * 60.0f;
    constexpr float SmallMoonDays = 17.0f;
    constexpr float BigMoonDays = 46.0f;
    constexpr float StartTime = DayLength * (8.0f / 24.0f); // new worlds start at 08:00

    // Sky color behind the 3D world (night blue, day blue, warm at dawn and dusk).
    Color BackgroundColor(double worldTime);

    // Draws the sky as a smooth gradient: deep blue at the top, lighter at the
    // horizon, dark at night and warm at dawn and dusk. The horizon follows the
    // camera pitch. Call in 2D before the 3D world is drawn.
    void DrawSkyGradient(const Player& player, double worldTime, int screenWidth, int screenHeight);

    // Draws the night tint and the stars. Call in 2D right after EndMode3D.
    // Stars outside the view are not drawn.
    void DrawOverlay(const Player& player, double worldTime, int screenWidth, int screenHeight);

    // Draws the sun and the two moons as 3D spheres far from the camera.
    // Call inside BeginMode3D with the world camera. Bodies out of view are skipped.
    void DrawBodies(const Camera3D& camera, double worldTime, int screenWidth, int screenHeight);

    // Sun light for the world: direction to the sun (unit vector), strength
    // (0 at night, 1 in full day) and the sun colour (white at noon, warm at
    // dawn and dusk).
    Vector3 SunDirection(double worldTime);
    float SunStrength(double worldTime);
    Color SunColor(double worldTime);

    // Solar eclipse: how much of the sun disk a moon covers (0 = none, 1 =
    // full cover). When a moon lines up with the sun, the sky darkens and the
    // moon casts its shadow on the land.
    float EclipseStrength(double worldTime);

    // Draws the moon shadow casters into the sun shadow pass. Call inside the
    // shadow pass while the depth shader is active. The spheres sit near the
    // player along the moon direction, sized so their shadow matches the moon
    // disk in the sky. Moons away from the sun draw nothing.
    void DrawEclipseCasters(double worldTime, Vector3 center);

    // Writes the clock text, for example "Day 3  14:05".
    void FormatClock(double worldTime, char* out, int outSize);
}
