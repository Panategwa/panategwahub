#include "stamina.h"
#include "raylib.h"
#include <cstdio>

// One labelled bar: dark background, colored fill, border. Large text with a
// dark shadow so the values can be read from further away.
static void DrawStatBar(int x, int y, int width, int height, const char* label, float value, float maxValue, Color fill)
{
    float percent = 0.0f;
    if (maxValue > 0.0f)
        percent = value / maxValue;
    if (percent < 0.0f) percent = 0.0f;
    if (percent > 1.0f) percent = 1.0f;

    DrawRectangleRounded(Rectangle{ (float)(x - 3), (float)(y - 3), (float)(width + 6), (float)(height + 6) }, 0.4f, 8, Color{ 10, 14, 24, 200 });
    DrawRectangle(x, y, width, height, Color{ 46, 52, 68, 220 });
    if (percent > 0.0f)
    {
        DrawRectangle(x, y, (int)(width * percent), height, fill);
        DrawRectangle(x, y, (int)(width * percent), 4, Color{ 255, 255, 255, 55 });
    }
    DrawRectangleLinesEx(Rectangle{ (float)x, (float)y, (float)width, (float)height }, 2.0f, Color{ 225, 232, 245, 220 });

    char text[64];
    std::snprintf(text, sizeof(text), "%s  %d", label, (int)(value + 0.5f));
    DrawText(text, x + 2, y - 29, 24, Color{ 0, 0, 0, 220 });
    DrawText(text, x, y - 31, 24, Color{ 240, 244, 252, 255 });
}

void DrawStaminaBar(const Player& player, int screenWidth, int screenHeight)
{
    (void)screenWidth;
    const int barWidth = 320;
    const int barHeight = 24;
    const int padding = 30;
    const int spacing = 62;
    const int x = padding;

    // Bottom bar: stamina. Above it, in this order: thirst, hunger, health.
    int y = screenHeight - barHeight - padding;

    // Stamina: smooth color gradient (green -> yellow -> red).
    float staminaPercent = player.maxStamina > 0.0f ? player.stamina / player.maxStamina : 0.0f;
    if (staminaPercent < 0.0f) staminaPercent = 0.0f;
    if (staminaPercent > 1.0f) staminaPercent = 1.0f;
    Color staminaColor;
    if (staminaPercent > 0.5f)
    {
        float t = (staminaPercent - 0.5f) / 0.5f;
        staminaColor = Color{ (unsigned char)(200 * (1.0f - t)), (unsigned char)(200), 0, 230 };
    }
    else
    {
        float t = staminaPercent / 0.5f;
        staminaColor = Color{ (unsigned char)(200), (unsigned char)(200 * t), 0, 230 };
    }
    DrawStatBar(x, y, barWidth, barHeight, "Stamina", player.stamina, player.maxStamina, staminaColor);

    y -= spacing;
    DrawStatBar(x, y, barWidth, barHeight, "Thirst", player.thirst, player.maxThirst, Color{ 70, 150, 235, 235 });

    y -= spacing;
    DrawStatBar(x, y, barWidth, barHeight, "Hunger", player.hunger, player.maxHunger, Color{ 235, 150, 45, 235 });

    y -= spacing;
    // Health turns orange-red when it is low; under 50 it pulses a little.
    float healthFrac = player.maxHealth > 0.0f ? player.health / player.maxHealth : 0.0f;
    Color healthColor = healthFrac > 0.5f ? Color{ 225, 65, 65, 235 } : Color{ 245, 115, 55, 240 };
    DrawStatBar(x, y, barWidth, barHeight, "Health", player.health, player.maxHealth, healthColor);

    if (player.bleeding)
    {
        const char* bleed = "BLEEDING!";
        int bw = MeasureText(bleed, 30);
        int bx = x;
        int by = y - 74;
        DrawText(bleed, bx + 2, by + 2, 30, Color{ 0, 0, 0, 230 });
        DrawText(bleed, bx, by, 30, Color{ 255, 95, 85, 255 });
        const char* tip = "Bandage (F) stops the bleeding";
        DrawText(tip, bx + bw + 10, by + 4, 24, Color{ 0, 0, 0, 220 });
        DrawText(tip, bx + bw + 8, by + 2, 24, Color{ 255, 210, 200, 255 });
    }

    if (healthFrac <= 0.5f && healthFrac > 0.0f)
    {
        const char* low = "LOW HEALTH";
        DrawText(low, x + 2, y - 62, 24, Color{ 0, 0, 0, 220 });
        DrawText(low, x, y - 64, 24, Color{ 255, 140, 120, 255 });
    }
}
