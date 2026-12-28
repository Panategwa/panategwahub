#include "sky.h"
#include "raymath.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace
{
    const float PI2 = 6.28318530718f;

    float Clamp01(float v)
    {
        return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
    }

    float Smooth(float e0, float e1, float v)
    {
        float t = Clamp01((v - e0) / (e1 - e0));
        return t * t * (3.0f - 2.0f * t);
    }

    unsigned char MixByte(unsigned char a, unsigned char b, float t)
    {
        float v = (float)a + ((float)b - (float)a) * Clamp01(t);
        if (v < 0.0f) v = 0.0f;
        if (v > 255.0f) v = 255.0f;
        return (unsigned char)(v + 0.5f);
    }

    Color MixColor(Color a, Color b, float t)
    {
        return Color{ MixByte(a.r, b.r, t), MixByte(a.g, b.g, t), MixByte(a.b, b.b, t), 255 };
    }

    float Hash01(int i, unsigned int seed)
    {
        unsigned int h = (unsigned int)i * 374761393u + seed * 1442695041u;
        h = (h ^ (h >> 13)) * 1274126177u;
        h ^= h >> 16;
        return (float)(h & 0xFFFFFFu) / (float)0xFFFFFFu;
    }

    struct SkyState
    {
        int dayNumber;
        float dayFraction;
        Vector3 sunDir;
        Vector3 smallMoonDir;
        Vector3 bigMoonDir;
        float daylight;
        float night;
        float dusk;
        float smallPhase;
        float bigPhase;
    };

    SkyState ComputeState(double worldTime)
    {
        SkyState s;
        double dayPos = std::fmod(worldTime, (double)Sky::DayLength);
        if (dayPos < 0.0) dayPos += Sky::DayLength;
        s.dayFraction = (float)(dayPos / Sky::DayLength);
        s.dayNumber = (int)(worldTime / Sky::DayLength) + 1;

        // Sun: rises in the east at 06:00, highest at 12:00, sets at 18:00.
        float sunAngle = (s.dayFraction - 0.25f) * PI2;
        s.sunDir = Vector3Normalize(Vector3{ std::cos(sunAngle), std::sin(sunAngle), 0.35f });

        // Small moon: one orbit every 17 days.
        double smallTurns = worldTime / ((double)Sky::SmallMoonDays * Sky::DayLength);
        float smallAngle = (float)(smallTurns - std::floor(smallTurns)) * PI2 + 1.1f;
        s.smallMoonDir = Vector3Normalize(Vector3{ std::cos(smallAngle), std::sin(smallAngle) * 0.85f, 0.30f });
        s.smallPhase = smallAngle - sunAngle;

        // Big moon: one orbit every 46 days.
        double bigTurns = worldTime / ((double)Sky::BigMoonDays * Sky::DayLength);
        float bigAngle = (float)(bigTurns - std::floor(bigTurns)) * PI2 + 2.4f;
        s.bigMoonDir = Vector3Normalize(Vector3{ std::cos(bigAngle), std::sin(bigAngle) * 0.90f, 0.25f });
        s.bigPhase = bigAngle - sunAngle;

        s.daylight = Smooth(-0.12f, 0.18f, s.sunDir.y);
        s.night = 1.0f - s.daylight;
        s.dusk = Clamp01(1.0f - std::fabs(s.sunDir.y) / 0.30f);
        return s;
    }

    // Projects a world direction into screen space for the 90 degree camera.
    bool ProjectDirection(Vector3 dir, const Player& player, int sw, int sh, float& sx, float& sy)
    {
        float yawObj = std::atan2(dir.x, dir.z);
        float rel = yawObj - player.yaw;
        while (rel > PI) rel -= PI2;
        while (rel < -PI) rel += PI2;
        float elev = std::asinf(dir.y < -1.0f ? -1.0f : (dir.y > 1.0f ? 1.0f : dir.y));
        float relY = elev - player.pitch;

        if (rel <= -1.45f || rel >= 1.45f) return false;
        if (relY <= -1.35f || relY >= 1.35f) return false;

        float aspect = (float)sw / (float)sh;
        float tanHalfY = std::tan(45.0f * DEG2RAD);
        float tanHalfX = tanHalfY * aspect;
        sx = (float)sw * 0.5f + (std::tan(rel) / tanHalfX) * ((float)sw * 0.5f);
        sy = (float)sh * 0.5f - (std::tan(relY) / tanHalfY) * ((float)sh * 0.5f);
        return sx > -220.0f && sx < (float)sw + 220.0f && sy > -220.0f && sy < (float)sh + 220.0f;
    }

    void DrawDisc(float x, float y, float radius, Color color)
    {
        DrawCircleV(Vector2{ x, y }, radius, color);
    }
}

namespace Sky
{
    Color BackgroundColor(double worldTime)
    {
        SkyState s = ComputeState(worldTime);
        Color night = Color{ 8, 12, 32, 255 };
        Color day = Color{ 102, 191, 255, 255 };
        Color dusk = Color{ 232, 126, 78, 255 };
        Color c = MixColor(night, day, s.daylight);
        c = MixColor(c, dusk, s.dusk * 0.45f);
        return c;
    }

    void Draw(const Player& player, double worldTime, int sw, int sh)
    {
        SkyState s = ComputeState(worldTime);

        // 1. Night and dusk tint over the 3D world. It sits under the HUD.
        if (s.night > 0.01f)
        {
            int a = (int)(150.0f * s.night);
            DrawRectangle(0, 0, sw, sh, Color{ 8, 14, 38, (unsigned char)(a > 255 ? 255 : a) });
        }
        if (s.dusk > 0.01f)
        {
            int a = (int)(46.0f * s.dusk);
            DrawRectangle(0, 0, sw, sh, Color{ 255, 128, 62, (unsigned char)(a > 255 ? 255 : a) });
        }

        // 2. Stars: more visible in the middle of the night.
        if (s.night > 0.05f)
        {
            double now = GetTime();
            for (int i = 0; i < 170; i++)
            {
                float x = Hash01(i * 3 + 1, 17u) * (float)sw;
                float y = Hash01(i * 3 + 2, 53u) * (float)sh * 0.78f;
                float twinkle = 0.55f + 0.45f * std::sin((float)now * 1.6f + (float)i * 1.7f);
                int a = (int)(215.0f * s.night * twinkle);
                int size = (Hash01(i * 3 + 3, 91u) > 0.85f) ? 3 : 2;
                DrawRectangle((int)x, (int)y, size, size, Color{ 235, 240, 255, (unsigned char)(a > 255 ? 255 : a) });
            }
        }

        // 3. Sun.
        if (s.sunDir.y > -0.05f)
        {
            float x, y;
            if (ProjectDirection(s.sunDir, player, sw, sh, x, y))
            {
                int vis = (int)(255.0f * Clamp01((s.sunDir.y + 0.05f) / 0.10f));
                Color sunColor = MixColor(Color{ 255, 178, 96, 255 }, Color{ 255, 245, 205, 255 }, s.daylight);
                DrawDisc(x, y, 104.0f, Color{ 255, 214, 130, (unsigned char)(28 * vis / 255) });
                DrawDisc(x, y, 74.0f, Color{ 255, 226, 150, (unsigned char)(52 * vis / 255) });
                DrawDisc(x, y, 46.0f, Color{ sunColor.r, sunColor.g, sunColor.b, (unsigned char)vis });
            }
        }

        // 4. Small moon (17-day orbit).
        if (s.smallMoonDir.y > -0.03f)
        {
            float x, y;
            if (ProjectDirection(s.smallMoonDir, player, sw, sh, x, y))
            {
                float vis = Clamp01((s.smallMoonDir.y + 0.03f) / 0.12f) * (1.0f - 0.55f * s.daylight);
                int a = (int)(245.0f * vis);
                float r = 21.0f;
                DrawDisc(x, y, r * 2.2f, Color{ 170, 200, 255, (unsigned char)(24 * a / 255) });
                DrawDisc(x, y, r, Color{ 206, 216, 234, (unsigned char)a });
                DrawDisc(x - r * 0.32f, y - r * 0.22f, r * 0.20f, Color{ 160, 172, 196, (unsigned char)(a * 0.7f) });
                DrawDisc(x + r * 0.28f, y + r * 0.26f, r * 0.15f, Color{ 160, 172, 196, (unsigned char)(a * 0.6f) });
                // Shadow disc makes a moon phase.
                float ox = std::cos(s.smallPhase) * r * 1.05f;
                float oy = std::sin(s.smallPhase) * r * 0.28f;
                DrawDisc(x + ox, y + oy, r * 0.98f, Color{ 8, 12, 26, (unsigned char)(215 * a / 255) });
            }
        }

        // 5. Big moon (46-day orbit).
        if (s.bigMoonDir.y > -0.03f)
        {
            float x, y;
            if (ProjectDirection(s.bigMoonDir, player, sw, sh, x, y))
            {
                float vis = Clamp01((s.bigMoonDir.y + 0.03f) / 0.12f) * (1.0f - 0.5f * s.daylight);
                int a = (int)(250.0f * vis);
                float r = 47.0f;
                DrawDisc(x, y, r * 1.9f, Color{ 190, 210, 255, (unsigned char)(26 * a / 255) });
                DrawDisc(x, y, r, Color{ 236, 226, 198, (unsigned char)a });
                DrawDisc(x - r * 0.30f, y - r * 0.24f, r * 0.22f, Color{ 196, 184, 158, (unsigned char)(a * 0.75f) });
                DrawDisc(x + r * 0.26f, y + r * 0.20f, r * 0.16f, Color{ 196, 184, 158, (unsigned char)(a * 0.7f) });
                DrawDisc(x + r * 0.06f, y - r * 0.48f, r * 0.11f, Color{ 196, 184, 158, (unsigned char)(a * 0.6f) });
                float ox = std::cos(s.bigPhase) * r * 1.05f;
                float oy = std::sin(s.bigPhase) * r * 0.26f;
                DrawDisc(x + ox, y + oy, r * 0.98f, Color{ 8, 12, 26, (unsigned char)(220 * a / 255) });
            }
        }
    }

    void FormatClock(double worldTime, char* out, int outSize)
    {
        SkyState s = ComputeState(worldTime);
        int minutes = (int)(s.dayFraction * 24.0f * 60.0f);
        int hh = (minutes / 60) % 24;
        int mm = minutes % 60;
        std::snprintf(out, outSize, "Day %d  %02d:%02d", s.dayNumber, hh, mm);
    }
}
