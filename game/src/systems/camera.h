#pragma once
#include "game.h"
#include "raylib.h"

static const float CAMERA_EYE_HEIGHT = 1.5f;

void UpdateCamera(float yaw, float pitch, Vector3 position, Camera3D& camera, float eyeHeight = CAMERA_EYE_HEIGHT);
void DrawCrosshair(int screenWidth, int screenHeight, Color color = WHITE);

// View culling: true when a sphere (point + radius) is inside the camera view.
// Objects that return false are behind the player or off screen and are not drawn.
bool InViewCone(const Camera3D& camera, Vector3 point, float radius, float aspect);