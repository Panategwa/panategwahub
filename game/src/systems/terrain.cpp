#include "terrain.h"
#include "texture.h"
#include "raymath.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
    constexpr float Step = Terrain::Size / (Terrain::Resolution - 1);
    constexpr float SPAWN_X = 0.0f;
    constexpr float SPAWN_Z = 40.0f;
    constexpr float SPAWN_FLAT_RADIUS = 8.0f;
    constexpr float SPAWN_BLEND_RADIUS = 16.0f;
    constexpr float TEXTURE_TILE = 4.0f; // world units per texture repeat
    constexpr float EDGE_RIM_WIDTH = 14.0f;

    struct Lake
    {
        float x;
        float z;
        float radius;
    };

    // Small lakes spread over the world. The basin is carved below the water
    // level inside the radius, with a smooth bank that blends into the land.
    const Lake LAKES[] = {
        {  -45.0f,  -50.0f, 22.0f },
        {   85.0f,   60.0f, 28.0f },
        {   55.0f,  -85.0f, 30.0f },
        { -100.0f,  -90.0f, 26.0f },
        {  -95.0f,   95.0f, 24.0f },
        {  130.0f,  -10.0f, 20.0f },
        {   20.0f,  150.0f, 22.0f }
    };
    constexpr float LAKE_BANK_WIDTH = 9.0f;
    constexpr float LAKE_DEPTH = 3.2f;

    float g_heights[Terrain::Resolution][Terrain::Resolution];

    // ---- Noise -------------------------------------------------------------

    float Hash2(int x, int z, unsigned int seed)
    {
        unsigned int h = (unsigned int)x * 374761393u + (unsigned int)z * 668265263u + seed * 1442695041u;
        h = (h ^ (h >> 13)) * 1274126177u;
        h ^= h >> 16;
        return (float)(h & 0xFFFFFFu) / (float)0xFFFFFFu; // 0..1
    }

    float Smooth(float t) { return t * t * (3.0f - 2.0f * t); }

    float SmoothStep(float edge0, float edge1, float value)
    {
        float t = std::clamp((value - edge0) / (edge1 - edge0), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    float ValueNoise(float x, float z, unsigned int seed)
    {
        int xi = (int)std::floor(x);
        int zi = (int)std::floor(z);
        float fx = Smooth(x - (float)xi);
        float fz = Smooth(z - (float)zi);

        float a = Hash2(xi, zi, seed);
        float b = Hash2(xi + 1, zi, seed);
        float c = Hash2(xi, zi + 1, seed);
        float d = Hash2(xi + 1, zi + 1, seed);

        float top = a + (b - a) * fx;
        float bottom = c + (d - c) * fx;
        return top + (bottom - top) * fz;
    }

    // Fractal noise: several octaves of value noise, result in 0..1.
    float Fbm(float x, float z, unsigned int seed)
    {
        float sum = 0.0f;
        float amplitude = 0.5f;
        float frequency = 1.0f;
        float total = 0.0f;
        for (int octave = 0; octave < 4; octave++)
        {
            sum += amplitude * ValueNoise(x * frequency, z * frequency, seed + (unsigned int)octave * 101u);
            total += amplitude;
            amplitude *= 0.5f;
            frequency *= 2.0f;
        }
        return sum / total;
    }

    // ---- Mesh --------------------------------------------------------------

    Mesh g_mesh = { 0 };
    Material g_material = { 0 };
    bool g_meshBuilt = false;

    void BuildMesh()
    {
        const int N = Terrain::Resolution;
        const int vertexCount = N * N;
        const int triangleCount = (N - 1) * (N - 1) * 2;

        // raylib's UnloadMesh frees these arrays with RL_FREE, so they must be
        // allocated with MemAlloc (the same allocator). Passing std::vector
        // memory here made the free corrupt the heap and crash on quit.
        float* vertices = (float*)MemAlloc((size_t)vertexCount * 3 * sizeof(float));
        float* normals = (float*)MemAlloc((size_t)vertexCount * 3 * sizeof(float));
        float* uvs = (float*)MemAlloc((size_t)vertexCount * 2 * sizeof(float));
        unsigned char* colors = (unsigned char*)MemAlloc((size_t)vertexCount * 4);
        unsigned short* indices = (unsigned short*)MemAlloc((size_t)triangleCount * 3 * sizeof(unsigned short));

        Vector3 sun = Vector3Normalize(Vector3{ 0.45f, 0.80f, 0.35f });

        for (int j = 0; j < N; j++)
        {
            for (int i = 0; i < N; i++)
            {
                int index = j * N + i;
                float x = -Terrain::HalfSize + i * Step;
                float z = -Terrain::HalfSize + j * Step;
                float h = g_heights[j][i];

                Vector3 n = Terrain::Normal(x, z);
                float sunlight = std::clamp(Vector3DotProduct(n, sun), 0.0f, 1.0f);
                float light = 0.55f + 0.45f * sunlight;

                // Steep faces get a slightly warm, rocky tint; flat grass keeps
                // the full brightness of the texture.
                float slope = 1.0f - n.y;
                float rock = std::clamp((slope - 0.12f) / 0.25f, 0.0f, 1.0f);
                unsigned char r = (unsigned char)(light * 255.0f);
                unsigned char g = (unsigned char)(light * (255.0f - 22.0f * rock));
                unsigned char b = (unsigned char)(light * (255.0f - 45.0f * rock));

                vertices[index * 3 + 0] = x;
                vertices[index * 3 + 1] = h;
                vertices[index * 3 + 2] = z;

                normals[index * 3 + 0] = n.x;
                normals[index * 3 + 1] = n.y;
                normals[index * 3 + 2] = n.z;

                uvs[index * 2 + 0] = x / TEXTURE_TILE;
                uvs[index * 2 + 1] = z / TEXTURE_TILE;

                colors[index * 4 + 0] = r;
                colors[index * 4 + 1] = g;
                colors[index * 4 + 2] = b;
                colors[index * 4 + 3] = 255;
            }
        }

        int k = 0;
        for (int j = 0; j < N - 1; j++)
        {
            for (int i = 0; i < N - 1; i++)
            {
                unsigned short a = (unsigned short)(j * N + i);
                unsigned short b = (unsigned short)((j + 1) * N + (i + 1));
                unsigned short c = (unsigned short)(j * N + (i + 1));
                unsigned short d = (unsigned short)((j + 1) * N + i);

                // Counter-clockwise seen from above, so the front face points up.
                indices[k++] = a; indices[k++] = b; indices[k++] = c;
                indices[k++] = a; indices[k++] = d; indices[k++] = b;
            }
        }

        g_mesh.vertexCount = vertexCount;
        g_mesh.triangleCount = triangleCount;
        g_mesh.vertices = vertices;
        g_mesh.normals = normals;
        g_mesh.texcoords = uvs;
        g_mesh.colors = colors;
        g_mesh.indices = indices;
        UploadMesh(&g_mesh, false);

        g_material = LoadMaterialDefault();
        Texture2D grass = Texture_GetGrass();
        SetTextureWrap(grass, TEXTURE_WRAP_REPEAT);
        // Smooth filtering hides the pixel grid at a distance and stops the
        // repeating texture from shimmering on far hills.
        SetTextureFilter(grass, TEXTURE_FILTER_BILINEAR);
        g_material.maps[MATERIAL_MAP_DIFFUSE].texture = grass;

        g_meshBuilt = true;
    }

    // Height of the natural land at a point, before lakes and the spawn area.
    float NaturalHeight(float x, float z, unsigned int seed)
    {
        float broad = Fbm(x * 0.008f, z * 0.008f, seed);                          // big shapes
        float hills = Fbm(x * 0.030f, z * 0.030f, seed + 17u);                    // small bumps
        float ridgeBase = Fbm(x * 0.012f, z * 0.012f, seed + 53u);                // mountain spines
        float ridge = 1.0f - std::fabs(2.0f * ridgeBase - 1.0f);

        // Masks: where the noise is high the land becomes mountains, where the
        // other noise is high it becomes flat plains.
        float mountainMask = SmoothStep(0.48f, 0.66f, Fbm(x * 0.006f + 13.7f, z * 0.006f - 8.2f, seed + 211u));
        float flatMask = SmoothStep(0.50f, 0.68f, Fbm(x * 0.007f - 41.3f, z * 0.007f + 22.9f, seed + 311u));

        float relief = 1.0f - 0.88f * flatMask;
        float h = 5.0f + broad * 10.0f * (1.0f - 0.65f * flatMask); // gentle base, flatter in plains
        h += (hills - 0.5f) * 8.0f * relief;
        h += mountainMask * (ridge * ridge * 40.0f + ridge * 5.0f);
        return h;
    }
}

namespace Terrain
{
    void Generate(unsigned int seed)
    {
        for (int j = 0; j < Resolution; j++)
        {
            for (int i = 0; i < Resolution; i++)
            {
                float x = -HalfSize + i * Step;
                float z = -HalfSize + j * Step;

                float h = NaturalHeight(x, z, seed);

                // Raise the outer edge into a soft rim so the world border is a
                // natural hill line and not a cut-off plane.
                float edgeDistance = HalfSize - std::max(std::fabs(x), std::fabs(z));
                if (edgeDistance < EDGE_RIM_WIDTH)
                {
                    float t = 1.0f - std::clamp(edgeDistance / EDGE_RIM_WIDTH, 0.0f, 1.0f);
                    h += t * t * 10.0f;
                }

                // Carve the lakes: a basin under the water level inside the
                // radius, then a bank that blends back up into the land.
                for (const Lake& lake : LAKES)
                {
                    float dx = x - lake.x;
                    float dz = z - lake.z;
                    float d = std::sqrt(dx * dx + dz * dz);
                    if (d >= lake.radius + LAKE_BANK_WIDTH)
                        continue;

                    if (d < lake.radius)
                    {
                        float t = d / lake.radius;
                        float bed = WaterLevel - LAKE_DEPTH * (1.0f - t * t);
                        h = std::min(h, bed);
                    }
                    else
                    {
                        float t = Smooth((d - lake.radius) / LAKE_BANK_WIDTH);
                        h = WaterLevel * (1.0f - t) + h * t;
                    }
                }

                g_heights[j][i] = h;
            }
        }

        // Keep a flat area around the spawn point so the player never starts on
        // a steep slope, then blend back into the natural terrain.
        float spawnHeight = std::max(Height(SPAWN_X, SPAWN_Z), WaterLevel + 1.5f);
        for (int j = 0; j < Resolution; j++)
        {
            for (int i = 0; i < Resolution; i++)
            {
                float x = -HalfSize + i * Step;
                float z = -HalfSize + j * Step;
                float dx = x - SPAWN_X;
                float dz = z - SPAWN_Z;
                float d = std::sqrt(dx * dx + dz * dz);
                if (d < SPAWN_BLEND_RADIUS)
                {
                    float t = std::clamp((d - SPAWN_FLAT_RADIUS) / (SPAWN_BLEND_RADIUS - SPAWN_FLAT_RADIUS), 0.0f, 1.0f);
                    t = Smooth(t);
                    g_heights[j][i] = spawnHeight + (g_heights[j][i] - spawnHeight) * t;
                }
            }
        }
    }

    float Height(float x, float z)
    {
        float fx = std::clamp((x + HalfSize) / Step, 0.0f, (float)(Resolution - 1));
        float fz = std::clamp((z + HalfSize) / Step, 0.0f, (float)(Resolution - 1));

        int i0 = std::min((int)fx, Resolution - 2);
        int j0 = std::min((int)fz, Resolution - 2);
        float tx = fx - (float)i0;
        float tz = fz - (float)j0;

        float h00 = g_heights[j0][i0];
        float h10 = g_heights[j0][i0 + 1];
        float h01 = g_heights[j0 + 1][i0];
        float h11 = g_heights[j0 + 1][i0 + 1];

        float top = h00 + (h10 - h00) * tx;
        float bottom = h01 + (h11 - h01) * tx;
        return top + (bottom - top) * tz;
    }

    Vector3 Normal(float x, float z)
    {
        float dhx = (Height(x + Step, z) - Height(x - Step, z)) / (2.0f * Step);
        float dhz = (Height(x, z + Step) - Height(x, z - Step)) / (2.0f * Step);
        return Vector3Normalize(Vector3{ -dhx, 1.0f, -dhz });
    }

    float FloorHeight(float x, float z)
    {
        return std::max(Height(x, z), WaterLevel - FloatDepth);
    }

    bool IsWater(float x, float z)
    {
        return Height(x, z) < WaterLevel;
    }

    void Draw()
    {
        if (!g_meshBuilt)
            BuildMesh();

        DrawMesh(g_mesh, g_material, MatrixIdentity());

        // Transparent water surface for the lakes. The depth test hides the
        // parts that are under land, so only the basins show blue water.
        BeginBlendMode(BLEND_ALPHA);
        DrawPlane(Vector3{ 0.0f, WaterLevel, 0.0f }, Vector2{ Size, Size }, Color{ 40, 115, 205, 130 });
        EndBlendMode();
    }

    void Unload()
    {
        if (!g_meshBuilt)
            return;

        UnloadMaterial(g_material);
        UnloadMesh(g_mesh);
        g_mesh = Mesh{ 0 };
        g_material = Material{ 0 };
        g_meshBuilt = false;
    }
}
