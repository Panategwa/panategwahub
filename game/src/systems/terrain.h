#pragma once
#include "raylib.h"

// Heightmap terrain. The world is a flat square of Size x Size units, centered
// on (0, 0). Heights come from a grid of Resolution x Resolution samples built
// from layered noise (one fixed seed per world). The same grid is used for the
// drawn mesh and for the physics queries, so the player and items stand exactly
// on the visible ground.
//
// The world has three kinds of land:
//   - flat plains (gentle fields with small bumps)
//   - hills
//   - mountain ranges (tall, sharp ridges)
// Small lakes sit in basins dug below WaterLevel. A transparent water plane is
// drawn at WaterLevel, and the player floats on it (see FloorHeight).
namespace Terrain
{
    constexpr float Size = 360.0f;            // world width and depth
    constexpr float HalfSize = Size / 2.0f;
    constexpr float Limit = HalfSize - 0.5f;  // player cannot walk past this
    constexpr int Resolution = 241;           // height samples per side

    constexpr float WaterLevel = 0.0f;        // every basin below this holds water
    constexpr float FloatDepth = 0.9f;        // feet sink this far under the water

    // Small impact crater around the crashed ship near the spawn point.
    constexpr float CrashX = 0.0f;
    constexpr float CrashZ = 45.0f;
    constexpr float CrashRadius = 6.5f;

    // Builds the heightmap for the given seed.
    void Generate(unsigned int seed);

    // True when the point lies inside the brown impact crater (used for the
    // brown ground layer and for keeping plants and trees away from it).
    bool InCrashCrater(float x, float z, float extraRadius = 0.0f);

    // Ground height at a world position (bilinear sample between grid points).
    float Height(float x, float z);

    // Height of the drawn ground at a world position. This follows the mesh
    // triangles exactly (Height() is a smooth bilinear sample that can differ
    // by a few centimetres on slopes), so things drawn on the ground can sit
    // just above it without sinking in.
    float SurfaceHeight(float x, float z);

    // Surface normal at a world position (used for shading and map colors).
    Vector3 Normal(float x, float z);

    // Height a body rests on: the ground, or the water surface when the ground
    // is under water, so the player floats on lakes.
    float FloorHeight(float x, float z);

    // True when the ground at this position is below the water level.
    bool IsWater(float x, float z);

    // Lights the terrain from the sun. Faces turned to the sun get bright,
    // faces turned away stay in shade. sunDir points to the sun, strength is
    // 0 at night and 1 in full day, sunlight is the sun colour (warm at dawn
    // and dusk). Call once per frame before Draw; the colour buffer is only
    // rebuilt when the sun moved enough to change the light.
    void UpdateSunLight(Vector3 sunDir, float strength, Color sunlight);

    // Sets the shader used to draw the terrain mesh (the sun shadow shader).
    // Pass a shader with id 0 to go back to the default shader.
    void SetSceneShader(Shader shader);

    // Draws the terrain mesh with the grass texture and the water plane.
    // Call inside BeginMode3D.
    void Draw();

    // Draws only the solid terrain mesh with the given shader. Used in the sun
    // shadow pass: the land then blocks sun rays like any other caster.
    void DrawDepth(Shader shader);

    // Frees the mesh and material. Call before CloseWindow.
    void Unload();
}
