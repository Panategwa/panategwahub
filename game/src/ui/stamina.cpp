#include "stamina.h"
#include "raylib.h"
#include <cstdio>

// One labelled bar: dark background, colored fill, border.
static void DrawStatBar(int x, int y, int width, int height, const char* label, float value, float maxValue, Color fill)
{
    float percent = 0.0f;
    if (maxValue > 0.0f)
        percent = value / maxValue;
    if (percent < 0.0f) percent = 0.0f;
    if (percent > 1.0f) percent = 1.0f;

    DrawRectangle(x, y, width, height, Color{ 50, 50, 50, 200 });
    DrawRectangle(x, y, (int)(width * percent), height, fill);
    // Small bright edge on top of the fill so the bar looks raised.
    DrawRectangle(x, y, (int)(width * percent), 3, Color{ 255, 255, 255, 50 });
    DrawRectangleLines(x, y, width, height, BLACK);

    char text[48];
    std::snprintf(text, sizeof(text), "%s %d", label, (int)(value + 0.5f));
    DrawText(text, x, y - 19, 16, BLACK);
    DrawText(text, x + 1, y - 18, 16, Color{ 255, 255, 255, 130 });
    DrawText(text, x, y - 19, 16, BLACK);
}

void DrawStaminaBar(const Player& player, int screenWidth, int screenHeight)
{
    (void)screenWidth;
    const int barWidth = 220;
    const int barHeight = 18;
    const int padding = 20;
    const int spacing = 42;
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
        staminaColor = Color{ (unsigned char)(200 * (1.0f - t)), (unsigned char)(200), 0, 220 };
    }
    else
    {
        float t = staminaPercent / 0.5f;
        staminaColor = Color{ (unsigned char)(200), (unsigned char)(200 * t), 0, 220 };
    }
    DrawStatBar(x, y, barWidth, barHeight, "Stamina", player.stamina, player.maxStamina, staminaColor);

    y -= spacing;
    DrawStatBar(x, y, barWidth, barHeight, "Thirst", player.thirst, player.maxThirst, Color{ 70, 150, 235, 225 });

    y -= spacing;
    DrawStatBar(x, y, barWidth, barHeight, "Hunger", player.hunger, player.maxHunger, Color{ 235, 150, 45, 225 });

    y -= spacing;
    // Health turns darker red when it is low.
    Color healthColor = player.health / (player.maxHealth > 0.0f ? player.maxHealth : 1.0f) > 0.35f
        ? Color{ 225, 65, 65, 230 } : Color{ 245, 120, 60, 235 };
    DrawStatBar(x, y, barWidth, barHeight, "Health", player.health, player.maxHealth, healthColor);
}
