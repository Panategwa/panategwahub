#pragma once
#include "raylib.h"

// Heightmap terrain. The world is a flat square of Size x Size units, centered
// on (0, 0). Heights come from a grid of Resolution x Resolution samples built
// from layered noise (one fixed seed per world). The same grid is used for the
// drawn mesh and for the physics queries, so the player and items stand exactly
// on the visible ground.
namespace Terrain
{
    constexpr float Size = 160.0f;            // world width and depth
    constexpr float HalfSize = Size / 2.0f;
    constexpr float Limit = HalfSize - 0.5f;  // player cannot walk past this
    constexpr int Resolution = 161;           // height samples per side

    // Builds the heightmap for the given seed.
    void Generate(unsigned int seed);

    // Ground height at a world position (bilinear sample between grid points).
    float Height(float x, float z);

    // Surface normal at a world position (used for shading).
    Vector3 Normal(float x, float z);

    // Draws the terrain mesh with the grass texture. Call inside BeginMode3D.
    void Draw();

    // Frees the mesh and material. Call before CloseWindow.
    void Unload();
}
