#pragma once
#include "raylib.h"
#include "game.h"

// Real sun rays (light shafts).
//
// The 3D scene writes its depth into the frame target. This pass looks at that
// depth from the sun's place on the screen: every sky pixel sends a line toward
// the sun and keeps only the sky parts. Where a boulder, tree or hill covers
// the sky, the line has a gap, so the ray stops at that object instead of
// running over it. The result is drawn additively on top of the frame.
namespace GodRays
{
    // Takes the scene frame target and adds a depth texture to it. Call after
    // the target is created, with no target active.
    bool Init(RenderTexture2D sceneTarget);

    // Frees the depth texture, shader and ray target. Call before the scene
    // target is unloaded.
    void Unload();

    // True when the pass is ready.
    bool Ready();

    // Builds the ray image for this frame. Call after the scene target is
    // finished (after EndTextureMode) and before drawing the frame. Strength
    // is low at night and near zero at dawn and dusk.
    void Render(const Player& player, double worldTime);

    // Draws the rays on top of the current 2D target, inside the given screen
    // rectangle. Call inside BeginDrawing. Tint is the sun colour.
    void Draw(Rectangle dest, Color tint);
}
