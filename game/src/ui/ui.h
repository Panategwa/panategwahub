#pragma once
#include "raylib.h"
#include "styles.h"
#include "../systems/input.h"
#include "../systems/audio.h"

inline Color DarkenColor(Color color, float factor)
{
    return Color{
        (unsigned char)(color.r * factor),
        (unsigned char)(color.g * factor),
        (unsigned char)(color.b * factor),
        color.a
    };
}

inline Color GetOutlineColor(Color backgroundColor)
{
    return DarkenColor(backgroundColor, Styles::ButtonBorderDarken);
}

inline Color LiftColor(Color c, int amount)
{
    int r = (int)c.r + amount, g = (int)c.g + amount, b = (int)c.b + amount;
    if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255;
    return Color{ (unsigned char)r, (unsigned char)g, (unsigned char)b, c.a };
}

// Rounded panel with a soft drop shadow, used by all menus and overlays.
inline void DrawPanelBox(Rectangle rect, Color bg, Color border, float roundness = 0.08f, float borderWidth = 2.0f)
{
    DrawRectangleRounded(Rectangle{ rect.x + 2.0f, rect.y + 5.0f, rect.width, rect.height }, roundness, 8, Color{ 0, 0, 0, 80 });
    DrawRectangleRounded(rect, roundness, 8, bg);
    DrawRectangleRoundedLinesEx(rect, roundness, 8, borderWidth, border);
}

inline bool DrawUiButton(Rectangle rect, const char* text, Color backgroundColor)
{
    Vector2 mouse = PointerPos();
    bool hovered = CheckCollisionPointRec(mouse, rect);
    bool pressed = hovered && PointerDown();

    Color bg = hovered ? LiftColor(backgroundColor, 26) : backgroundColor;
    Color outline = DarkenColor(bg, 0.62f);
    float y = rect.y + (pressed ? 2.0f : 0.0f);

    DrawRectangleRounded(Rectangle{ rect.x + 1.0f, rect.y + 4.0f, rect.width, rect.height }, 0.32f, 8, Color{ 0, 0, 0, 75 });
    DrawRectangleRounded(Rectangle{ rect.x, y, rect.width, rect.height }, 0.32f, 8, bg);
    DrawRectangleRoundedLinesEx(Rectangle{ rect.x, y, rect.width, rect.height }, 0.32f, 8, 2.0f, outline);
    DrawRectangleRoundedLinesEx(Rectangle{ rect.x + 3.0f, y + 3.0f, rect.width - 6.0f, rect.height - 6.0f }, 0.32f, 8, 1.0f, Color{ 255, 255, 255, 28 });

    int fontSize = Styles::ButtonFontSize;
    while (fontSize > 16 && MeasureText(text, fontSize) > (int)rect.width - 22)
        fontSize -= 2;
    int lum = ((int)bg.r * 299 + (int)bg.g * 587 + (int)bg.b * 114) / 1000;
    Color textColor = lum < 140 ? Color{ 245, 247, 252, 255 } : Color{ 18, 22, 34, 255 };
    DrawText(text,
        (int)(rect.x + rect.width / 2 - MeasureText(text, fontSize) / 2),
        (int)(y + rect.height / 2 - fontSize / 2 - 2),
        fontSize, textColor);

    bool clicked = hovered && PointerPressed();
    if (clicked) AudioPlay(GameSound::Click);
    return clicked;
}

inline bool DrawUiButton(Rectangle rect, const char* text)
{
    return DrawUiButton(rect, text, Styles::ButtonDefaultBg);
}

// Vertical gradient fill (top -> bottom), drawn in horizontal bands.
inline void DrawVGradient(Color top, Color bottom, int width, int height, int step = 2)
{
    int bands = height / step + 1;
    for (int i = 0; i < bands; i++)
    {
        float t = (float)i / (float)(bands - 1);
        Color c = {
            (unsigned char)(top.r + (bottom.r - top.r) * t),
            (unsigned char)(top.g + (bottom.g - top.g) * t),
            (unsigned char)(top.b + (bottom.b - top.b) * t),
            (unsigned char)(top.a + (bottom.a - top.a) * t)
        };
        DrawRectangle(0, i * step, width, step + 1, c);
    }
}

// Text with a soft drop shadow for depth.
inline void DrawTextShadowed(const char* text, int x, int y, int size, Color color, Color shadow = BLACK, int off = 3)
{
    DrawText(text, x + off, y + off, size, shadow);
    DrawText(text, x, y, size, color);
}