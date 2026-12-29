#pragma once
#include "raylib.h"

// Real sun shadows from a shadow map.
//
// Each frame the world is drawn once from the sun's point of view into a depth
// map. The normal scene pass then asks that map one question for every pixel:
// "does a sun ray reach this point, or did something block it?" A blocked ray
// is drawn as shade. This replaces the old hand-drawn ground shadow shapes.
//
// The map only covers the area around the player, so the cost stays the same
// everywhere in the world. It is drawn at 2048 x 2048 and is skipped at night
// or when the sun is below the horizon.
namespace SunLight
{
    // Loads the shaders and creates the shadow map. Call after InitWindow.
    void Init();

    // Frees the shaders and the shadow map. Call before CloseWindow.
    void Unload();

    // True when the shaders and the shadow map are ready.
    bool Ready();

    // Starts the shadow pass: binds the shadow map and points the projection
    // and view matrices from the sun. Returns false when shadows are off
    // (night, sun below the horizon, or not ready), in which case the caller
    // must not draw the shadow pass. viewW/viewH is the size of the scene target
    // that must be restored afterwards.
    bool BeginShadowPass(Vector3 sunDir, Vector3 center, float strength, int viewW, int viewH);

    // The camera to use for view culling during the shadow pass.
    Camera3D ShadowCamera();

    // Shader for the shadow pass: writes depth only.
    Shader DepthShader();

    // Ends the shadow pass and restores the scene framebuffer and matrices.
    void EndShadowPass();

    // Turns on the scene shader that samples the shadow map. Call inside
    // BeginMode3D, before drawing the world and the terrain. strength is the
    // sun strength (0 at night, 1 in full day).
    void BeginScene(Vector3 sunDir, float strength);

    // Turns the scene shader off again.
    void EndScene();

    // Shader for the terrain mesh (has vertex normals, so it gets a tighter
    // shadow test and less visible striping on slopes).
    Shader TerrainShader();
}
