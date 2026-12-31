#include "godrays.h"
#include "sky.h"
#include "raymath.h"
#include "rlgl.h"
#include "external/glad.h"

#include <cmath>

namespace
{
    const int RAY_W = 960;
    const int RAY_H = 540;
    const int DESIGN_W = 1920;
    const int DESIGN_H = 1080;
    const float PI2 = 6.28318530718f;

    Shader g_shader = { 0 };
    RenderTexture2D g_rays = { 0 };
    unsigned int g_depthTexture = 0;
    int g_sceneWidth = 0;
    int g_sceneHeight = 0;
    int g_locSunUV = -1;
    int g_locAspect = -1;
    int g_locStrength = -1;
    int g_locTime = -1;
    bool g_ready = false;
    float g_lastStrength = 0.0f;

    const char* RAY_VERTEX =
        "#version 330\n"
        "in vec3 vertexPosition;\n"
        "in vec2 vertexTexCoord;\n"
        "in vec4 vertexColor;\n"
        "uniform mat4 mvp;\n"
        "out vec2 fragTexCoord;\n"
        "out vec4 fragColor;\n"
        "void main()\n"
        "{\n"
        "    fragTexCoord = vertexTexCoord;\n"
        "    fragColor = vertexColor;\n"
        "    gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
        "}\n";

    // texture0 is the depth buffer of the scene. Depth (0,0) is the bottom
    // left corner, so the lookup flips the screen y.
    const char* RAY_FRAGMENT =
        "#version 330\n"
        "in vec2 fragTexCoord;\n"
        "in vec4 fragColor;\n"
        "out vec4 finalColor;\n"
        "uniform sampler2D texture0;\n"
        "uniform vec4 colDiffuse;\n"
        "uniform vec2 sunUV;\n"
        "uniform float aspect;\n"
        "uniform float strength;\n"
        "uniform float uTime;\n"
        "float skyAt(vec2 s)\n"
        "{\n"
        "    vec2 q = clamp(s, 0.0, 1.0);\n"
        "    // Only open sky is far enough to reach this depth. The sun and the\n"
        "    // moons sit at a distance of 700, so they stay below it and stop the\n"
        "    // rays at their edge instead of letting the rays shine over them.\n"
        "    return step(0.999998, texture(texture0, vec2(q.x, 1.0 - q.y)).r);\n"
        "}\n"
        "void main()\n"
        "{\n"
        "    vec2 s = fragTexCoord;\n"
        "    // Only open sky shines. A boulder or tree pixel stays dark, so a\n"
        "    // ray that comes from behind it ends at its edge.\n"
        "    float skyHere = skyAt(s);\n"
        "    const int N = 56;\n"
        "    vec2 delta = (sunUV - s) / float(N);\n"
        "    float jitter = fract(sin(dot(gl_FragCoord.xy, vec2(12.9898, 78.233))) * 43758.5453);\n"
        "    vec2 uv = s + delta * jitter;\n"
        "    float decay = 1.0;\n"
        "    float sum = 0.0;\n"
        "    for (int i = 0; i < N; i++)\n"
        "    {\n"
        "        uv += delta;\n"
        "        sum += skyAt(uv) * decay;\n"
        "        decay *= 0.982;\n"
        "    }\n"
        "    float rays = sum / float(N);\n"
        "    // Separate beams around the sun, like light through thin cloud gaps.\n"
        "    // The angle around the sun is the same along one ray, so each beam\n"
        "    // is a full ray from the sun outward.\n"
        "    // Only whole turns of k keep the pattern smooth where atan wraps.\n"
        "    float ang = atan(s.y - sunUV.y, (s.x - sunUV.x) * aspect);\n"
        "    float k = ang * 9.0;\n"
        "    float n1 = 0.5 + 0.5 * sin(k + 1.6 * sin(k + 1.3 + uTime * 0.05));\n"
        "    float n2 = 0.5 + 0.5 * sin(k * 2.0 + 0.8 + 1.9 * sin(k + 2.1 + uTime * 0.03));\n"
        "    float n3 = 0.5 + 0.5 * sin(k * 3.0 + 2.4 + uTime * 0.02);\n"
        "    float beams = smoothstep(0.28, 0.78, n1 * 0.50 + n2 * 0.33 + n3 * 0.17);\n"
        "    float gap = mix(0.30, 1.0, beams);\n"
        "    // Light is strongest near the sun and fades away from it.\n"
        "    float d = length((s - sunUV) * vec2(aspect, 1.0));\n"
        "    float fade = exp(-d * 0.85);\n"
        "    rays = rays * fade * gap * skyHere * strength;\n"
        "    finalColor = vec4(vec3(1.0, 0.96, 0.86) * rays * 0.62, 1.0);\n"
        "}\n";

    float Clamp01(float v)
    {
        return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
    }
}

namespace GodRays
{
    bool Init(RenderTexture2D sceneTarget)
    {
        if (g_ready)
            return true;
        if (rlGetVersion() != RL_OPENGL_33)
        {
            TraceLog(LOG_WARNING, "RAYS: the ray pass needs an OpenGL 3.3 window; sun rays are off");
            return false;
        }

        g_sceneWidth = sceneTarget.texture.width;
        g_sceneHeight = sceneTarget.texture.height;

        // Readable depth texture on the scene target, so the ray shader can
        // tell open sky from the boulder in front of it.
        g_depthTexture = rlLoadTextureDepth(g_sceneWidth, g_sceneHeight, false);
        if (g_depthTexture == 0)
            return false;
        rlTextureParameters(g_depthTexture, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_NEAREST);
        rlTextureParameters(g_depthTexture, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_NEAREST);
        rlTextureParameters(g_depthTexture, RL_TEXTURE_WRAP_S, RL_TEXTURE_WRAP_CLAMP);
        rlTextureParameters(g_depthTexture, RL_TEXTURE_WRAP_T, RL_TEXTURE_WRAP_CLAMP);
        rlFramebufferAttach(sceneTarget.id, g_depthTexture, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
        rlEnableFramebuffer(sceneTarget.id);
        bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        rlEnableFramebuffer(0);
        if (!complete)
        {
            TraceLog(LOG_WARNING, "RAYS: the scene depth buffer could not be attached; sun rays are off");
            rlUnloadTexture(g_depthTexture);
            g_depthTexture = 0;
            return false;
        }

        g_shader = LoadShaderFromMemory(RAY_VERTEX, RAY_FRAGMENT);
        if (g_shader.id == 0)
        {
            TraceLog(LOG_WARNING, "RAYS: the ray shader could not be loaded; sun rays are off");
            rlUnloadTexture(g_depthTexture);
            g_depthTexture = 0;
            return false;
        }
        g_locSunUV = GetShaderLocation(g_shader, "sunUV");
        g_locAspect = GetShaderLocation(g_shader, "aspect");
        g_locStrength = GetShaderLocation(g_shader, "strength");
        g_locTime = GetShaderLocation(g_shader, "uTime");

        g_rays = LoadRenderTexture(RAY_W, RAY_H);
        if (g_rays.id == 0)
        {
            UnloadShader(g_shader);
            g_shader = Shader{ 0 };
            rlUnloadTexture(g_depthTexture);
            g_depthTexture = 0;
            return false;
        }
        SetTextureFilter(g_rays.texture, TEXTURE_FILTER_BILINEAR);
        g_ready = true;
        return true;
    }

    void Unload()
    {
        if (g_rays.id) UnloadRenderTexture(g_rays);
        g_rays = RenderTexture2D{ 0 };
        if (g_shader.id) UnloadShader(g_shader);
        g_shader = Shader{ 0 };
        // The depth texture was attached to the scene target. Remove it here,
        // before the caller unloads the scene target itself.
        if (g_depthTexture) rlUnloadTexture(g_depthTexture);
        g_depthTexture = 0;
        g_ready = false;
        g_lastStrength = 0.0f;
    }

    bool Ready()
    {
        return g_ready;
    }

    void Render(const Player& player, double worldTime)
    {
        g_lastStrength = 0.0f;
        if (!g_ready)
            return;

        Vector3 dir = Sky::SunDirection(worldTime);
        float daylight = Sky::SunStrength(worldTime);
        // Rays grow with the sun's height and fade out when it is at the horizon.
        float lift = Clamp01((dir.y + 0.02f) / 0.10f);
        // A solar eclipse hides the sun, so the rays fade with it.
        float strength = daylight * lift * (1.0f - 0.9f * Sky::EclipseStrength(worldTime));
        if (strength < 0.02f)
            return;

        // Place the sun on the screen with the exact camera basis the scene
        // uses. The old flat atan(tan) form was only right at zero pitch, so
        // the ray centre drifted away from the real sun at other angles.
        float cp = std::cos(player.pitch);
        Vector3 forward = { cp * std::sin(player.yaw), std::sin(player.pitch), cp * std::cos(player.yaw) };
        Vector3 right = Vector3Normalize(Vector3CrossProduct(forward, Vector3{ 0.0f, 1.0f, 0.0f }));
        Vector3 up = Vector3CrossProduct(right, forward);
        float along = Vector3DotProduct(dir, forward);
        if (along <= 0.08f)
            return;
        float xc = Vector3DotProduct(dir, right) / along;
        float yc = Vector3DotProduct(dir, up) / along;

        float aspect = (float)DESIGN_W / (float)DESIGN_H;
        float tanHalfY = std::tan(45.0f * DEG2RAD);
        float tanHalfX = tanHalfY * aspect;
        // Right of the camera maps to right on the screen.
        float sx = (float)DESIGN_W * 0.5f + (xc / tanHalfX) * ((float)DESIGN_W * 0.5f);
        float sy = (float)DESIGN_H * 0.5f - (yc / tanHalfY) * ((float)DESIGN_H * 0.5f);
        if (sx < -(float)DESIGN_W || sx > (float)DESIGN_W * 2.0f || sy < -(float)DESIGN_H || sy > (float)DESIGN_H * 2.0f)
            return;
        float sunUV[2] = { sx / (float)DESIGN_W, sy / (float)DESIGN_H };

        // Draw the scene depth texture as the source quad: the batch binds it
        // to texture0, so the shader reads the real depth of this frame.
        Texture2D depthView = { g_depthTexture, (float)g_sceneWidth, (float)g_sceneHeight, 1, 1 };
        Rectangle depthSource = { 0.0f, 0.0f, (float)g_sceneWidth, (float)g_sceneHeight };
        Rectangle rayDest = { 0.0f, 0.0f, (float)RAY_W, (float)RAY_H };

        BeginTextureMode(g_rays);
        ClearBackground(BLANK);
        rlDisableDepthTest();
        BeginShaderMode(g_shader);
        SetShaderValue(g_shader, g_locSunUV, sunUV, SHADER_UNIFORM_VEC2);
        SetShaderValue(g_shader, g_locAspect, &aspect, SHADER_UNIFORM_FLOAT);
        SetShaderValue(g_shader, g_locStrength, &strength, SHADER_UNIFORM_FLOAT);
        float now = (float)GetTime();
        SetShaderValue(g_shader, g_locTime, &now, SHADER_UNIFORM_FLOAT);
        DrawTexturePro(depthView, depthSource, rayDest, Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
        EndShaderMode();
        rlEnableDepthTest();
        EndTextureMode();
        g_lastStrength = strength;
    }

    void Draw(Rectangle dest, Color tint)
    {
        if (!g_ready || g_lastStrength <= 0.0f)
            return;
        Rectangle source = { 0.0f, 0.0f, (float)RAY_W, -(float)RAY_H };
        BeginBlendMode(BLEND_ADDITIVE);
        DrawTexturePro(g_rays.texture, source, dest, Vector2{ 0.0f, 0.0f }, 0.0f, tint);
        EndBlendMode();
    }
}
