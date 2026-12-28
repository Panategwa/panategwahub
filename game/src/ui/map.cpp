#include "map.h"
#include "../systems/terrain.h"

#include <algorithm>
#include <cmath>

namespace
{
    Color MixColor(Color a, Color b, float t)
    {
        t = std::clamp(t, 0.0f, 1.0f);
        return Color{
            (unsigned char)(a.r + (b.r - a.r) * t),
            (unsigned char)(a.g + (b.g - a.g) * t),
            (unsigned char)(a.b + (b.b - a.b) * t),
            255
        };
    }

    // Flat 2D color for a terrain spot: water, grass, rock on slopes, snow on peaks.
    Color GetMapTerrainColor(float x, float z)
    {
        float h = Terrain::Height(x, z);
        if (h < Terrain::WaterLevel)
        {
            float depth = std::clamp((Terrain::WaterLevel - h) / 3.2f, 0.0f, 1.0f);
            Color shallow = Color{ 70, 140, 215, 255 };
            Color deep = Color{ 28, 76, 160, 255 };
            return MixColor(shallow, deep, depth);
        }

        Vector3 n = Terrain::Normal(x, z);
        float slope = 1.0f - n.y;
        float rock = std::clamp((slope - 0.10f) / 0.28f, 0.0f, 1.0f);
        float snow = std::clamp((h - 40.0f) / 12.0f, 0.0f, 1.0f);

        Color lowGrass = Color{ 78, 150, 72, 255 };
        Color highGrass = Color{ 108, 140, 76, 255 };
        Color rockColor = Color{ 136, 128, 118, 255 };
        Color snowColor = Color{ 240, 244, 250, 255 };

        Color c = MixColor(lowGrass, highGrass, std::clamp(h / 24.0f, 0.0f, 1.0f));
        c = MixColor(c, rockColor, rock);
        c = MixColor(c, snowColor, snow);
        return c;
    }
}

void DrawMapOverlay(const Game& game, int screenWidth, int screenHeight)
{
    const int mapPixels = 744;
    const int pad = 28;
    const int panelW = mapPixels + pad * 2;
    const int panelH = mapPixels + pad * 2 + 116;

    Rectangle panel = {
        (float)((screenWidth - panelW) / 2),
        (float)((screenHeight - panelH) / 2),
        (float)panelW,
        (float)panelH
    };
    DrawRectangle(0, 0, screenWidth, screenHeight, Color{ 0, 0, 0, 120 });
    DrawRectangleRec(panel, Color{ 22, 27, 40, 245 });
    DrawRectangleLinesEx(panel, 3.0f, Color{ 110, 135, 190, 255 });

    Rectangle map = { panel.x + pad, panel.y + 70.0f, (float)mapPixels, (float)mapPixels };
    const float cellSize = (float)mapPixels / (float)MAP_CELLS;
    const float worldCell = Terrain::Size / (float)MAP_CELLS;

    DrawText("Map", (int)panel.x + pad, (int)panel.y + 18, 36, RAYWHITE);
    const char* hint = "Press M to close";
    DrawText(hint, (int)(panel.x + panelW - pad - MeasureText(hint, 22)), (int)panel.y + 26, 22, Color{ 170, 185, 215, 255 });

    // Terrain and water for every explored cell. World -Z (the direction the
    // player faces at spawn) is at the top of the map.
    for (int cz = 0; cz < MAP_CELLS; cz++)
    {
        float worldZ = -Terrain::HalfSize + ((float)cz + 0.5f) * worldCell;
        for (int cx = 0; cx < MAP_CELLS; cx++)
        {
            Rectangle cell = {
                map.x + (float)cx * cellSize,
                map.y + (float)cz * cellSize,
                cellSize + 1.0f,
                cellSize + 1.0f
            };
            bool seen = cz * MAP_CELLS + cx < (int)game.explored.size() && game.explored[cz * MAP_CELLS + cx] != 0;
            if (!seen)
            {
                DrawRectangleRec(cell, Color{ 34, 40, 58, 255 });
            }
            else
            {
                float worldX = -Terrain::HalfSize + ((float)cx + 0.5f) * worldCell;
                DrawRectangleRec(cell, GetMapTerrainColor(worldX, worldZ));
            }
        }
    }
    DrawRectangleLinesEx(map, 2.0f, Color{ 70, 85, 120, 255 });

    // Dot for a world position, only if its cell has been explored.
    auto DrawMarker = [&](Vector3 pos, Color color, float size)
    {
        int cx = (int)std::floor((pos.x + Terrain::HalfSize) / worldCell);
        int cz = (int)std::floor((pos.z + Terrain::HalfSize) / worldCell);
        if (cx < 0 || cx >= MAP_CELLS || cz < 0 || cz >= MAP_CELLS) return;
        if (cz * MAP_CELLS + cx >= (int)game.explored.size()) return;
        if (game.explored[cz * MAP_CELLS + cx] == 0) return;
        float px = map.x + ((float)cx + 0.5f) * cellSize;
        float py = map.y + ((float)cz + 0.5f) * cellSize;
        DrawRectangleRec(Rectangle{ px - size / 2 - 1.0f, py - size / 2 - 1.0f, size + 2.0f, size + 2.0f }, Color{ 15, 18, 26, 255 });
        DrawRectangleRec(Rectangle{ px - size / 2, py - size / 2, size, size }, color);
    };

    const Color stickColor = Color{ 170, 105, 55, 255 };
    const Color rockColor = Color{ 205, 205, 210, 255 };
    const Color plantColor = Color{ 120, 235, 110, 255 };
    const Color boulderColor = Color{ 130, 122, 112, 255 };
    const Color fruitColor = Color{ 230, 70, 90, 255 };

    for (const auto& stick : game.sticks) DrawMarker(stick.position, stickColor, 4.0f);
    for (const auto& rock : game.rocks) DrawMarker(rock.position, rockColor, 5.0f);
    for (const auto& plant : game.plants) DrawMarker(plant.position, plantColor, 6.0f);
    for (const auto& food : game.foods) DrawMarker(food.position, fruitColor, 5.0f);
    for (const auto& boulder : game.boulders) DrawMarker(boulder.center, boulderColor, 8.0f);

    // Player marker, always visible.
    {
        float px = map.x + (game.player.position.x + Terrain::HalfSize) / worldCell * cellSize;
        float py = map.y + (game.player.position.z + Terrain::HalfSize) / worldCell * cellSize;
        DrawRectangleRec(Rectangle{ px - 6.0f, py - 6.0f, 12.0f, 12.0f }, Color{ 20, 30, 60, 255 });
        DrawRectangleRec(Rectangle{ px - 4.0f, py - 4.0f, 8.0f, 8.0f }, Color{ 90, 170, 255, 255 });
    }

    // Legend
    int legendY = (int)(map.y + mapPixels + 22.0f);
    int legendX = (int)map.x;
    auto DrawLegend = [&](const char* label, Color color)
    {
        DrawRectangle(legendX, legendY, 14, 14, color);
        DrawRectangleLines(legendX - 1, legendY - 1, 16, 16, Color{ 15, 18, 26, 255 });
        DrawText(label, legendX + 22, legendY - 4, 22, RAYWHITE);
        legendX += 22 + MeasureText(label, 22) + 26;
    };
    DrawLegend("Plant", plantColor);
    DrawLegend("Fruit", fruitColor);
    DrawLegend("Rock", rockColor);
    DrawLegend("Stick", stickColor);
    DrawLegend("Tree", boulderColor);
    DrawRectangle(legendX, legendY, 14, 14, Color{ 90, 170, 255, 255 });
    DrawRectangleLines(legendX - 1, legendY - 1, 16, 16, Color{ 15, 18, 26, 255 });
    DrawText("You", legendX + 22, legendY - 4, 22, RAYWHITE);
}
