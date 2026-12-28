#include "camera.h"
#include "raymath.h"

#include <algorithm>
#include <cmath>

static const float CAMERA_DISTANCE = 10.0f;

void UpdateCamera(float yaw, float pitch, Vector3 position, Camera3D& camera, float eyeHeight)
{
    Vector3 forward;
    forward.x = std::cos(pitch) * std::sin(yaw);
    forward.y = std::sin(pitch);
    forward.z = std::cos(pitch) * std::cos(yaw);
    
    camera.position = {
        position.x,
        position.y + eyeHeight,
        position.z
    };
    camera.target = {
        camera.position.x + forward.x * CAMERA_DISTANCE,
        camera.position.y + forward.y * CAMERA_DISTANCE,
        camera.position.z + forward.z * CAMERA_DISTANCE
    };
    camera.up = { 0.0f, 1.0f, 0.0f };
    camera.fovy = 90.0f;
    camera.projection = CAMERA_PERSPECTIVE;
}

bool InViewCone(const Camera3D& camera, Vector3 point, float radius, float aspect)
{
    Vector3 forward = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
    Vector3 to = Vector3Subtract(point, camera.position);
    float dist = Vector3Length(to);
    if (dist <= radius) return true;

    // The camera looks 90 degrees up and down; the corners of the screen are
    // farther out. An object is visible when its angle from the view center is
    // inside that corner angle plus the angle the object itself covers.
    float cornerAngle = std::atan(std::sqrt(1.0f + aspect * aspect));
    float bodyAngle = std::asin(std::min(1.0f, radius / dist));
    float limit = cornerAngle + bodyAngle + 0.03f;
    if (limit >= PI) return true;
    return Vector3DotProduct(forward, Vector3Scale(to, 1.0f / dist)) >= std::cos(limit);
}

void DrawCrosshair(int screenWidth, int screenHeight, Color color)
{
    int centerX = screenWidth / 2;
    int centerY = screenHeight / 2;
    int size = 15;
    int thickness = 2;

    // Draw horizontal line with thickness
    for (int i = -thickness/2; i <= thickness/2; i++)
    {
        DrawLine(centerX - size, centerY + i, centerX + size, centerY + i, color);
    }

    // Draw vertical line with thickness
    for (int i = -thickness/2; i <= thickness/2; i++)
    {
        DrawLine(centerX + i, centerY - size, centerX + i, centerY + size, color);
    }
}