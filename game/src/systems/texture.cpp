#include "texture.h"
#include "raylib.h"
#include <string>
#include <vector>
#include <filesystem>

namespace fs = std::filesystem;

static Texture2D g_grassTex = {0};
static bool g_grassLoaded = false;

// Looks for grass_texture.png next to the executable (CMake copies the textures
// folder there), then in the source tree above the executable, then relative to
// the working directory. No machine-specific paths are used.
static std::vector<std::string> GrassTextureCandidates()
{
    std::vector<std::string> paths;

    std::error_code error;
    fs::path exeDir = fs::path(GetApplicationDirectory());
    if (exeDir.empty()) exeDir = fs::current_path(error);

    paths.push_back((exeDir / "textures" / "grass_texture.png").string());
    paths.push_back((exeDir / "src" / "textures" / "grass_texture.png").string());

    fs::path dir = exeDir;
    for (int i = 0; i < 6; i++)
    {
        fs::path parent = dir.parent_path();
        if (parent.empty() || parent == dir) break;
        dir = parent;
        paths.push_back((dir / "src" / "textures" / "grass_texture.png").string());
        paths.push_back((dir / "textures" / "grass_texture.png").string());
    }

    paths.push_back("src/textures/grass_texture.png");
    paths.push_back("src\\textures\\grass_texture.png");
    return paths;
}

static Texture2D LoadGrassTextureSafe()
{
    Texture2D tex = { 0 };

    for (const std::string& path : GrassTextureCandidates())
    {
        std::error_code error;
        if (!fs::exists(path, error))
            continue;

        tex = LoadTexture(path.c_str());
        if (tex.id != 0)
        {
            TraceLog(LOG_INFO, "TEXTURE: loaded '%s' id=%u %dx%d format=%d",
                     path.c_str(), tex.id, tex.width, tex.height, tex.format);
            return tex;
        }
    }

    TraceLog(LOG_WARNING, "TEXTURE: grass texture not found, using flat green fallback");
    Image img = GenImageColor(64, 64, Color{40, 150, 40, 255});
    tex = LoadTextureFromImage(img);
    UnloadImage(img);
    return tex;
}

Texture2D Texture_LoadGrassSafe()
{
    return LoadGrassTextureSafe();
}

void Texture_EnsureGrassLoaded()
{
    if (g_grassLoaded) return;
    g_grassTex = LoadGrassTextureSafe();
    SetTextureFilter(g_grassTex, TEXTURE_FILTER_POINT);
    SetTextureWrap(g_grassTex, TEXTURE_WRAP_REPEAT);
    TraceLog(LOG_INFO, "TEXTURE: final grass id=%u %dx%d format=%d",
             g_grassTex.id, g_grassTex.width, g_grassTex.height, g_grassTex.format);
    g_grassLoaded = true;
}

Texture2D Texture_GetGrass()
{
    if (!g_grassLoaded) Texture_EnsureGrassLoaded();
    return g_grassTex;
}
