#include "sunlight.h"
#include "terrain.h"
#include "raymath.h"
#include "rlgl.h"
#include "external/glad.h"

#include <cmath>
#include <string>

namespace
{
    const int SHADOW_SIZE = 4096;
    // The covered square is wide so shadows stay visible when you look at the
    // land ahead, not only at your feet. The map cost is the same at any size.
    const float SHADOW_HALF = 70.0f;     // half size of the covered square (world units)
    const float LIGHT_DISTANCE = 200.0f; // light camera distance from the centre
    const float LIGHT_NEAR = 1.0f;
    const float LIGHT_FAR = 460.0f;

    Shader g_depthShader = { 0 };
    Shader g_sceneShader = { 0 };
    Shader g_terrainShader = { 0 };
    bool g_ready = false;

    unsigned int g_fbo = 0;
    unsigned int g_depthTexture = 0;

    Matrix g_shadowVP = { 0 };
    Camera3D g_shadowCamera = { 0 };

    unsigned int g_prevFbo = 0;
    int g_prevWidth = 0;
    int g_prevHeight = 0;
    Matrix g_oldProjection = { 0 };
    Matrix g_oldModelview = { 0 };
    bool g_inShadowPass = false;

    int g_locShadowVP = -1;
    int g_locSunDir = -1;
    int g_locStrength = -1;
    int g_locShadowMap = -1;
    int g_terrainLocShadowVP = -1;
    int g_terrainLocSunDir = -1;
    int g_terrainLocStrength = -1;
    int g_terrainLocShadowMap = -1;

    const char* SCENE_VERTEX =
        "#version 330\n"
        "in vec3 vertexPosition;\n"
        "in vec2 vertexTexCoord;\n"
        "in vec4 vertexColor;\n"
        "out vec2 fragTexCoord;\n"
        "out vec4 fragColor;\n"
        "out vec3 fragWorldPos;\n"
        "uniform mat4 mvp;\n"
        "uniform mat4 matModel;\n"
        "void main()\n"
        "{\n"
        "    fragTexCoord = vertexTexCoord;\n"
        "    fragColor = vertexColor;\n"
        "    // Batched shapes arrive here already moved to world space (raylib\n"
        "    // applies the model matrix on the CPU), so the vertex is the world\n"
        "    // position. The terrain mesh is also built in world space.\n"
        "    fragWorldPos = vertexPosition;\n"
        "    gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
        "}\n";

    const char* TERRAIN_VERTEX =
        "#version 330\n"
        "in vec3 vertexPosition;\n"
        "in vec2 vertexTexCoord;\n"
        "in vec3 vertexNormal;\n"
        "in vec4 vertexColor;\n"
        "out vec2 fragTexCoord;\n"
        "out vec4 fragColor;\n"
        "out vec3 fragWorldPos;\n"
        "out vec3 fragNormal;\n"
        "uniform mat4 mvp;\n"
        "uniform mat4 matModel;\n"
        "void main()\n"
        "{\n"
        "    fragTexCoord = vertexTexCoord;\n"
        "    fragColor = vertexColor;\n"
        "    fragWorldPos = (matModel * vec4(vertexPosition, 1.0)).xyz;\n"
        "    fragNormal = normalize(vertexNormal);\n"
        "    gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
        "}\n";

    // Shared by the scene shader and the terrain shader. The terrain version is
    // compiled with TERRAIN_SHADER defined, which switches on its normal output.
    const char* SCENE_FRAGMENT_BODY =
        "in vec2 fragTexCoord;\n"
        "in vec4 fragColor;\n"
        "in vec3 fragWorldPos;\n"
        "out vec4 finalColor;\n"
        "uniform sampler2D texture0;\n"
        "uniform vec4 colDiffuse;\n"
        "uniform sampler2D shadowMap;\n"
        "uniform mat4 shadowVP;\n"
        "uniform vec3 sunDir;\n"
        "uniform float shadowStrength;\n"
        "#ifdef TERRAIN_SHADER\n"
        "in vec3 fragNormal;\n"
        "#endif\n"
        "void main()\n"
        "{\n"
        "    vec4 color = texture(texture0, fragTexCoord) * colDiffuse * fragColor;\n"
        "#ifdef TERRAIN_SHADER\n"
        "    vec3 nrm = normalize(fragNormal);\n"
        "    float ndl = clamp(dot(nrm, sunDir), 0.0, 1.0);\n"
        "    // Slope-scaled normal offset: steep faces and grazing light need more\n"
        "    // room so the terrain does not shadow itself with dark stripes.\n"
        "    vec3 queryPos = fragWorldPos + nrm * (0.14 + 0.22 * (1.0 - ndl)) + sunDir * 0.03;\n"
        "    float depthBias = 0.00045 + 0.0009 * (1.0 - ndl);\n"
        "#else\n"
        "    vec3 queryPos = fragWorldPos + sunDir * 0.06;\n"
        "    float depthBias = 0.00050;\n"
        "#endif\n"
        "    float lit = 1.0;\n"
        "    if (shadowStrength > 0.001)\n"
        "    {\n"
        "        vec4 clip = shadowVP * vec4(queryPos, 1.0);\n"
        "        if (clip.w > 0.0)\n"
        "        {\n"
        "            vec3 p = clip.xyz / clip.w;\n"
        "            vec2 uv = p.xy * 0.5 + 0.5;\n"
        "            float depth = p.z * 0.5 + 0.5;\n"
        "            if (uv.x > 0.0 && uv.x < 1.0 && uv.y > 0.0 && uv.y < 1.0 && depth < 1.0)\n"
        "            {\n"
        "                // Fade the shadow out at the edge of the covered area so the\n"
        "                // border of the map never shows as a hard line.\n"
        "                float edge = min(min(uv.x, 1.0 - uv.x), min(uv.y, 1.0 - uv.y));\n"
        "                float fade = smoothstep(0.0, 0.07, edge);\n"
        "                vec2 texel = 1.0 / vec2(textureSize(shadowMap, 0));\n"
        "                // Soft shadow: 16 taps on a rotated Poisson disk, reading\n"
        "                // the depth map with bilinear filtering. The rotation and\n"
        "                // the wide disk turn the hard map edge into a smooth\n"
        "                // penumbra, so the shadow is no longer pixelated.\n"
        "                const vec2 POISSON[16] = vec2[16](\n"
        "                    vec2(-0.326, -0.406), vec2(-0.840, -0.074),\n"
        "                    vec2(-0.696,  0.457), vec2(-0.203,  0.621),\n"
        "                    vec2( 0.962, -0.195), vec2( 0.473, -0.480),\n"
        "                    vec2( 0.519,  0.767), vec2( 0.185, -0.893),\n"
        "                    vec2( 0.507,  0.064), vec2( 0.896,  0.412),\n"
        "                    vec2(-0.322, -0.933), vec2(-0.792, -0.598),\n"
        "                    vec2(-0.080,  0.280), vec2(-0.540,  0.850),\n"
        "                    vec2( 0.720, -0.620), vec2( 0.120, -0.560)\n"
        "                );\n"
        "                float seed = fract(sin(dot(fragWorldPos.xz, vec2(12.9898, 78.233))) * 43758.5453);\n"
        "                float angle = seed * 6.2831853;\n"
        "                float sr = sin(angle), cr = cos(angle);\n"
        "                float radius = 2.10;\n"
        "                float sum = 0.0;\n"
        "                for (int i = 0; i < 16; i++)\n"
        "                {\n"
        "                    vec2 offset = vec2(POISSON[i].x * cr - POISSON[i].y * sr, POISSON[i].x * sr + POISSON[i].y * cr);\n"
        "                    float occluder = texture(shadowMap, uv + offset * texel * radius).r;\n"
        "                    sum += step(depth - depthBias, occluder);\n"
        "                }\n"
        "                float open = smoothstep(0.06, 0.94, sum / 16.0);\n"
        "                open = mix(1.0, open, fade);\n"
        "                lit = mix(1.0, open, clamp(shadowStrength, 0.0, 1.0));\n"
        "            }\n"
        "        }\n"
        "    }\n"
        "    // Blocked rays leave the surface in cool sky shade instead of full\n"
        "    // light. A little warm bounce keeps the shadow from looking flat blue.\n"
        "    vec3 shade = color.rgb * vec3(0.48, 0.55, 0.72);\n"
        "    shade += color.rgb * vec3(0.05, 0.035, 0.02) * (1.0 - color.rgb);\n"
        "    color.rgb = mix(shade, color.rgb, lit);\n"
        "    finalColor = color;\n"
        "}\n";

    // Depth-only pass. The vertex shader reads the same inputs as the terrain
    // shader so the terrain mesh vertex array object works unchanged here.
    const char* DEPTH_VERTEX =
        "#version 330\n"
        "in vec3 vertexPosition;\n"
        "in vec2 vertexTexCoord;\n"
        "in vec3 vertexNormal;\n"
        "in vec4 vertexColor;\n"
        "out vec2 fragTexCoord;\n"
        "out vec3 fragNormal;\n"
        "out vec4 fragColor;\n"
        "uniform mat4 mvp;\n"
        "void main()\n"
        "{\n"
        "    fragTexCoord = vertexTexCoord;\n"
        "    fragNormal = vertexNormal;\n"
        "    fragColor = vertexColor;\n"
        "    gl_Position = mvp * vec4(vertexPosition, 1.0);\n"
        "}\n";

    // The shadow map has no colour attachment, so this output is thrown away;
    // it only keeps the vertex inputs alive so the mesh layout is a full match.
    const char* DEPTH_FRAGMENT =
        "#version 330\n"
        "in vec2 fragTexCoord;\n"
        "in vec3 fragNormal;\n"
        "in vec4 fragColor;\n"
        "out vec4 finalColor;\n"
        "void main()\n"
        "{\n"
        "    finalColor = fragColor + vec4(fragNormal * 0.000001, 0.0) + vec4(fragTexCoord * 0.000001, 0.0, 0.0);\n"
        "}\n";

    // Loads a shader from source and reports a clear error when it fails.
    Shader LoadChecked(const char* vertex, const char* fragment, const char* name)
    {
        Shader shader = LoadShaderFromMemory(vertex, fragment);
        if (shader.id == 0)
            TraceLog(LOG_WARNING, "SUN: %s shader could not be loaded", name);
        return shader;
    }
}

namespace SunLight
{
    void Init()
    {
        if (g_ready)
            return;
        if (rlGetVersion() != RL_OPENGL_33)
        {
            TraceLog(LOG_WARNING, "SUN: shadows need an OpenGL 3.3 window; sun shadows are off");
            return;
        }

        std::string sceneFragment = std::string("#version 330\n") + SCENE_FRAGMENT_BODY;
        std::string terrainFragment = std::string("#version 330\n#define TERRAIN_SHADER\n") + SCENE_FRAGMENT_BODY;

        g_depthShader = LoadChecked(DEPTH_VERTEX, DEPTH_FRAGMENT, "depth");
        g_sceneShader = LoadChecked(SCENE_VERTEX, sceneFragment.c_str(), "scene");
        g_terrainShader = LoadChecked(TERRAIN_VERTEX, terrainFragment.c_str(), "terrain");
        if (g_depthShader.id == 0 || g_sceneShader.id == 0 || g_terrainShader.id == 0)
        {
            if (g_depthShader.id) UnloadShader(g_depthShader);
            if (g_sceneShader.id) UnloadShader(g_sceneShader);
            if (g_terrainShader.id) UnloadShader(g_terrainShader);
            g_depthShader = Shader{ 0 };
            g_sceneShader = Shader{ 0 };
            g_terrainShader = Shader{ 0 };
            return;
        }

        g_depthTexture = rlLoadTextureDepth(SHADOW_SIZE, SHADOW_SIZE, false);
        // Bilinear depth reads: each PCF tap covers a soft area, not one texel.
        rlTextureParameters(g_depthTexture, RL_TEXTURE_MIN_FILTER, RL_TEXTURE_FILTER_LINEAR);
        rlTextureParameters(g_depthTexture, RL_TEXTURE_MAG_FILTER, RL_TEXTURE_FILTER_LINEAR);
        g_fbo = rlLoadFramebuffer();
        if (g_depthTexture == 0 || g_fbo == 0)
        {
            TraceLog(LOG_WARNING, "SUN: the shadow map could not be created; sun shadows are off");
            return;
        }
        rlFramebufferAttach(g_fbo, g_depthTexture, RL_ATTACHMENT_DEPTH, RL_ATTACHMENT_TEXTURE2D, 0);
        rlEnableFramebuffer(g_fbo);
        bool complete = glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        rlEnableFramebuffer(0);
        if (!complete)
        {
            TraceLog(LOG_WARNING, "SUN: the shadow map is not complete; sun shadows are off");
            return;
        }

        g_locShadowVP = GetShaderLocation(g_sceneShader, "shadowVP");
        g_locSunDir = GetShaderLocation(g_sceneShader, "sunDir");
        g_locStrength = GetShaderLocation(g_sceneShader, "shadowStrength");
        g_locShadowMap = GetShaderLocation(g_sceneShader, "shadowMap");
        g_terrainLocShadowVP = GetShaderLocation(g_terrainShader, "shadowVP");
        g_terrainLocSunDir = GetShaderLocation(g_terrainShader, "sunDir");
        g_terrainLocStrength = GetShaderLocation(g_terrainShader, "shadowStrength");
        g_terrainLocShadowMap = GetShaderLocation(g_terrainShader, "shadowMap");

        g_ready = true;
    }

    void Unload()
    {
        if (g_depthShader.id) UnloadShader(g_depthShader);
        if (g_sceneShader.id) UnloadShader(g_sceneShader);
        if (g_terrainShader.id) UnloadShader(g_terrainShader);
        g_depthShader = Shader{ 0 };
        g_sceneShader = Shader{ 0 };
        g_terrainShader = Shader{ 0 };
        if (g_fbo) rlUnloadFramebuffer(g_fbo);
        if (g_depthTexture) rlUnloadTexture(g_depthTexture);
        g_fbo = 0;
        g_depthTexture = 0;
        g_ready = false;
    }

    bool Ready()
    {
        return g_ready;
    }

    bool BeginShadowPass(Vector3 sunDir, Vector3 center, float strength, int viewW, int viewH)
    {
        if (!g_ready || strength < 0.03f || sunDir.y <= 0.02f)
            return false;

        // Orthonormal basis around the sun direction, used to snap the centre
        // to whole shadow-map pixels. Without the snap, shadows shimmer when
        // the player walks.
        Vector3 upRef = std::fabs(sunDir.y) > 0.98f ? Vector3{ 0.0f, 0.0f, 1.0f } : Vector3{ 0.0f, 1.0f, 0.0f };
        Vector3 right = Vector3Normalize(Vector3CrossProduct(upRef, sunDir));
        Vector3 upAlong = Vector3CrossProduct(sunDir, right);
        float texel = (SHADOW_HALF * 2.0f) / (float)SHADOW_SIZE;
        float cx = Vector3DotProduct(center, right);
        float cy = Vector3DotProduct(center, upAlong);
        Vector3 snapped = center;
        snapped = Vector3Add(snapped, Vector3Scale(right, std::round(cx / texel) * texel - cx));
        snapped = Vector3Add(snapped, Vector3Scale(upAlong, std::round(cy / texel) * texel - cy));

        // The sun camera sits above the land, out along the sun direction, and
        // looks back down along the rays toward the player.
        Vector3 lightPos = Vector3Add(snapped, Vector3Scale(sunDir, LIGHT_DISTANCE));
        g_shadowCamera.position = lightPos;
        g_shadowCamera.target = snapped;
        g_shadowCamera.up = upRef;
        g_shadowCamera.fovy = 90.0f;
        g_shadowCamera.projection = CAMERA_PERSPECTIVE;

        Matrix view = MatrixLookAt(lightPos, snapped, upRef);
        Matrix proj = MatrixOrtho(-SHADOW_HALF, SHADOW_HALF, -SHADOW_HALF, SHADOW_HALF, LIGHT_NEAR, LIGHT_FAR);
        g_shadowVP = MatrixMultiply(view, proj);

        g_prevFbo = rlGetActiveFramebuffer();
        g_prevWidth = viewW;
        g_prevHeight = viewH;
        g_oldProjection = rlGetMatrixProjection();
        g_oldModelview = rlGetMatrixModelview();

        rlDrawRenderBatchActive();
        rlEnableFramebuffer(g_fbo);
        rlViewport(0, 0, SHADOW_SIZE, SHADOW_SIZE);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        rlEnableDepthTest();
        glDepthMask(GL_TRUE);
        glClear(GL_DEPTH_BUFFER_BIT);

        rlSetMatrixProjection(proj);
        rlSetMatrixModelview(view);
        BeginShaderMode(g_depthShader);
        g_inShadowPass = true;
        return true;
    }

    Camera3D ShadowCamera()
    {
        return g_shadowCamera;
    }

    Shader DepthShader()
    {
        return g_depthShader;
    }

    void EndShadowPass()
    {
        if (!g_inShadowPass)
            return;
        rlDrawRenderBatchActive();
        EndShaderMode();
        rlEnableFramebuffer(g_prevFbo);
        rlViewport(0, 0, g_prevWidth, g_prevHeight);
        rlSetMatrixProjection(g_oldProjection);
        rlSetMatrixModelview(g_oldModelview);
        g_inShadowPass = false;
    }

    void BeginScene(Vector3 sunDir, float strength)
    {
        if (!g_ready)
            return;

        // Put the shadow map on texture slot 1 so it never fights with the
        // surface texture on slot 0.
        rlActiveTextureSlot(1);
        rlEnableTexture(g_depthTexture);
        rlActiveTextureSlot(0);

        Vector3 dir = Vector3Normalize(sunDir);
        float s = strength > 1.0f ? 1.0f : (strength < 0.0f ? 0.0f : strength);
        int unit = 1;

        // The scene shader and the terrain shader are two programs, so each
        // gets its own copy of the values. The program must be active while
        // its uniform values are set.
        rlEnableShader(g_sceneShader.id);
        SetShaderValue(g_sceneShader, g_locShadowMap, &unit, SHADER_UNIFORM_INT);
        SetShaderValueMatrix(g_sceneShader, g_locShadowVP, g_shadowVP);
        SetShaderValue(g_sceneShader, g_locSunDir, &dir, SHADER_UNIFORM_VEC3);
        SetShaderValue(g_sceneShader, g_locStrength, &s, SHADER_UNIFORM_FLOAT);

        rlEnableShader(g_terrainShader.id);
        SetShaderValue(g_terrainShader, g_terrainLocShadowMap, &unit, SHADER_UNIFORM_INT);
        SetShaderValueMatrix(g_terrainShader, g_terrainLocShadowVP, g_shadowVP);
        SetShaderValue(g_terrainShader, g_terrainLocSunDir, &dir, SHADER_UNIFORM_VEC3);
        SetShaderValue(g_terrainShader, g_terrainLocStrength, &s, SHADER_UNIFORM_FLOAT);

        BeginShaderMode(g_sceneShader);
    }

    void EndScene()
    {
        if (!g_ready)
            return;
        EndShaderMode();
        rlActiveTextureSlot(1);
        rlDisableTexture();
        rlActiveTextureSlot(0);
    }

    Shader TerrainShader()
    {
        return g_terrainShader;
    }
}
