#include "sky.h"
#include "raymath.h"
#include "rlgl.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace
{
    const float PI2 = 6.28318530718f;

    // The sun and moons sit this far from the camera (the world is only 360 wide).
    const float BodyDistance = 700.0f;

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

        // Big moon: one orbit every 46 days.
        double bigTurns = worldTime / ((double)Sky::BigMoonDays * Sky::DayLength);
        float bigAngle = (float)(bigTurns - std::floor(bigTurns)) * PI2 + 2.4f;
        s.bigMoonDir = Vector3Normalize(Vector3{ std::cos(bigAngle), std::sin(bigAngle) * 0.90f, 0.25f });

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
        return sx > -120.0f && sx < (float)sw + 120.0f && sy > -120.0f && sy < (float)sh + 120.0f;
    }

    // True when a body at the given sky direction can be seen by the camera.
    // cornerAngle is the angle from the view center to a screen corner, bodyAngle
    // is the half angle the body covers. Anything outside the view is skipped.
    bool BodyInView(const Camera3D& camera, Vector3 dir, float bodyAngle, float aspect)
    {
        Vector3 forward = Vector3Normalize(Vector3Subtract(camera.target, camera.position));
        float cornerAngle = std::atan(std::sqrt(1.0f + aspect * aspect)) * RAD2DEG;
        float limit = cornerAngle + bodyAngle * RAD2DEG + 2.0f;
        if (limit >= 179.0f) return true;
        return Vector3DotProduct(forward, dir) >= std::cos(limit * DEG2RAD);
    }

    // A body cannot be seen when the ground is in the way more than this.
    bool BodyAboveHorizon(Vector3 dir)
    {
        return dir.y > -0.12f;
    }

    Vector3 BodyPosition(const Camera3D& camera, Vector3 dir)
    {
        return Vector3Add(camera.position, Vector3Scale(dir, BodyDistance));
    }

    Color ShadeColor(Color lit, Color dark, float light)
    {
        float t = Clamp01((light + 0.08f) / 0.16f);
        return Color{ MixByte(dark.r, lit.r, t), MixByte(dark.g, lit.g, t), MixByte(dark.b, lit.b, t), 255 };
    }

    // A sphere whose colour follows the sun: the half that faces the sun is
    // lit and the other half is dark. This gives real moon phases in 3D.
    void DrawLitSphere(Vector3 center, float radius, Color lit, Color dark, Vector3 sunDir, int rings, int slices, unsigned char alpha)
    {
        rlBegin(RL_TRIANGLES);
        for (int i = 0; i < rings; i++)
        {
            float lat0 = PI * (float)i / rings;
            float lat1 = PI * (float)(i + 1) / rings;
            for (int j = 0; j < slices; j++)
            {
                float lon0 = PI2 * (float)j / slices;
                float lon1 = PI2 * (float)(j + 1) / slices;
                auto vertex = [&](float lat, float lon) {
                    Vector3 n = { std::sin(lat) * std::cos(lon), std::cos(lat), std::sin(lat) * std::sin(lon) };
                    Color c = ShadeColor(lit, dark, Vector3DotProduct(n, sunDir));
                    rlColor4ub(c.r, c.g, c.b, alpha);
                    rlVertex3f(center.x + n.x * radius, center.y + n.y * radius, center.z + n.z * radius);
                };
                vertex(lat0, lon0); vertex(lat1, lon1); vertex(lat1, lon0);
                vertex(lat0, lon0); vertex(lat0, lon1); vertex(lat1, lon1);
            }
        }
        rlEnd();
    }

    // Direction on a moon that faces the camera, for craters. a = left/right,
    // b = up/down, measured in moon radii.
    Vector3 CraterDir(Vector3 moonDir, float a, float b)
    {
        Vector3 toCam = Vector3Scale(moonDir, -1.0f);
        Vector3 right = Vector3Normalize(Vector3CrossProduct(Vector3{ 0.0f, 1.0f, 0.0f }, toCam));
        Vector3 up = Vector3CrossProduct(toCam, right);
        return Vector3Normalize(Vector3Add(Vector3Scale(toCam, 0.86f), Vector3Add(Vector3Scale(right, a), Vector3Scale(up, b))));
    }

    void DrawCrater(Vector3 moonPos, float moonR, Vector3 moonDir, float a, float b, float craterR, Color lit, Color dark, Vector3 sunDir, unsigned char alpha)
    {
        Vector3 d = CraterDir(moonDir, a, b);
        Color c = ShadeColor(lit, dark, Vector3DotProduct(d, sunDir));
        DrawSphereEx(Vector3Add(moonPos, Vector3Scale(d, moonR)), moonR * craterR, 8, 8, Color{ c.r, c.g, c.b, alpha });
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

    void DrawSkyGradient(const Player& player, double worldTime, int sw, int sh)
    {
        SkyState s = ComputeState(worldTime);
        Color horizon = BackgroundColor(worldTime);

        // The top of the sky is deeper and darker than the horizon in the day,
        // almost black at night and violet near dawn and dusk.
        Color zenithDay = { 48, 126, 226, 255 };
        Color zenithNight = { 4, 7, 20, 255 };
        Color zenithDusk = { 96, 84, 150, 255 };
        Color zenith = MixColor(zenithNight, zenithDay, s.daylight);
        zenith = MixColor(zenith, zenithDusk, s.dusk * 0.35f);

        // Screen height of the horizon for the current camera pitch.
        float tanHalf = std::tan(45.0f * DEG2RAD);
        float pitch = player.pitch;
        if (pitch > 60.0f * DEG2RAD) pitch = 60.0f * DEG2RAD;
        if (pitch < -60.0f * DEG2RAD) pitch = -60.0f * DEG2RAD;
        float hy = (float)sh * 0.5f + (std::tan(pitch) / tanHalf) * ((float)sh * 0.5f);
        int h = (int)hy;
        if (h < 0) h = 0;
        if (h > sh) h = sh;
        if (h > 0)
            DrawRectangleGradientV(0, 0, sw, h, zenith, horizon);
        if (h < sh)
            DrawRectangle(0, h, sw, sh - h, horizon);
    }

    void DrawOverlay(const Player& player, double worldTime, int sw, int sh)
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

        // 2. Stars: fixed places in the sky. Only stars in the view are drawn.
        if (s.night > 0.05f)
        {
            double now = GetTime();
            for (int i = 0; i < 220; i++)
            {
                float az = Hash01(i * 3 + 1, 17u) * PI2 - PI;
                float el = std::asinf(Hash01(i * 3 + 2, 53u) * 2.0f - 1.0f);
                if (el < 0.04f) continue; // below the horizon
                Vector3 dir = { std::cos(el) * std::sin(az), std::sin(el), std::cos(el) * std::cos(az) };
                float x, y;
                if (!ProjectDirection(dir, player, sw, sh, x, y)) continue;

                float twinkle = 0.55f + 0.45f * std::sin((float)now * 1.6f + (float)i * 1.7f);
                int a = (int)(215.0f * s.night * twinkle);
                int size = (Hash01(i * 3 + 3, 91u) > 0.85f) ? 3 : 2;
                DrawRectangle((int)x, (int)y, size, size, Color{ 235, 240, 255, (unsigned char)(a > 255 ? 255 : a) });
            }
        }
    }

    void DrawBodies(const Camera3D& camera, double worldTime, int sw, int sh)
    {
        SkyState s = ComputeState(worldTime);
        float aspect = (float)sw / (float)sh;

        // 1. Sun: a 3D sphere with two hollow-looking glow spheres around it.
        if (BodyAboveHorizon(s.sunDir))
        {
            float vis = Clamp01((s.sunDir.y + 0.12f) / 0.14f);
            float bodyAngle = std::atan(72.0f / BodyDistance);
            if (BodyInView(camera, s.sunDir, bodyAngle, aspect))
            {
                Vector3 p = BodyPosition(camera, s.sunDir);
                Color sunColor = MixColor(Color{ 255, 178, 96, 255 }, Color{ 255, 245, 205, 255 }, s.daylight);
                // The glow spheres do not write depth, so they never hide the sun.
                rlDisableDepthMask();
                DrawSphereEx(p, 72.0f, 12, 12, Color{ 255, 214, 130, (unsigned char)(30 * vis) });
                DrawSphereEx(p, 58.0f, 14, 14, Color{ 255, 226, 150, (unsigned char)(66 * vis) });
                rlDrawRenderBatchActive(); // draw the glow now, with no depth write
                rlEnableDepthMask();
                DrawSphereEx(p, 46.0f, 20, 20, Color{ sunColor.r, sunColor.g, sunColor.b, (unsigned char)(255 * vis) });

                // Visible sun rays: soft beams that spread out from the sun.
                // They are far behind the world, so hills and trees cover them
                // naturally and the light looks like it comes through gaps.
                if (vis > 0.02f)
                {
                    Vector3 toCam = Vector3Normalize(Vector3Subtract(camera.position, p));
                    Vector3 right = Vector3CrossProduct(Vector3{ 0.0f, 1.0f, 0.0f }, toCam);
                    if (Vector3Length(right) < 0.01f) right = Vector3{ 1.0f, 0.0f, 0.0f };
                    right = Vector3Normalize(right);
                    Vector3 upv = Vector3CrossProduct(toCam, right);

                    Color rayColor = MixColor(Color{ 255, 190, 110, 255 }, Color{ 255, 244, 214, 255 }, s.daylight);
                    float beamBase = vis * (0.35f + 0.65f * s.daylight);

                    // Soft shafts of light. Each shaft is a narrow quad that
                    // widens with distance and fades to nothing at the tip.
                    // Two layers (wide dim glow and thin bright beams) give a
                    // natural look instead of a hard starburst.
                    rlDisableDepthMask();
                    rlDisableBackfaceCulling();
                    BeginBlendMode(BLEND_ADDITIVE);
                    rlBegin(RL_TRIANGLES);
                    auto shaft = [&](float angle, float halfAngle, float inner, float length, int baseAlpha) {
                        Vector3 tipDir = Vector3Add(Vector3Scale(right, std::cos(angle)), Vector3Scale(upv, std::sin(angle)));
                        Vector3 leftDir = Vector3Add(Vector3Scale(right, std::cos(angle - halfAngle)), Vector3Scale(upv, std::sin(angle - halfAngle)));
                        Vector3 rightDir = Vector3Add(Vector3Scale(right, std::cos(angle + halfAngle)), Vector3Scale(upv, std::sin(angle + halfAngle)));
                        float midDist = inner + length * 0.42f;
                        float midHalf = halfAngle * 2.2f;
                        Vector3 midLeftDir = Vector3Add(Vector3Scale(right, std::cos(angle - midHalf)), Vector3Scale(upv, std::sin(angle - midHalf)));
                        Vector3 midRightDir = Vector3Add(Vector3Scale(right, std::cos(angle + midHalf)), Vector3Scale(upv, std::sin(angle + midHalf)));
                        Vector3 bL = Vector3Add(p, Vector3Scale(leftDir, inner));
                        Vector3 bR = Vector3Add(p, Vector3Scale(rightDir, inner));
                        Vector3 mL = Vector3Add(p, Vector3Scale(midLeftDir, midDist));
                        Vector3 mR = Vector3Add(p, Vector3Scale(midRightDir, midDist));
                        Vector3 tip = Vector3Add(p, Vector3Scale(tipDir, inner + length));
                        int midAlpha = baseAlpha + baseAlpha / 4;
                        if (midAlpha > 255) midAlpha = 255;
                        auto v = [&](Vector3 pos, int alpha) {
                            rlColor4ub(rayColor.r, rayColor.g, rayColor.b, (unsigned char)alpha);
                            rlVertex3f(pos.x, pos.y, pos.z);
                        };
                        v(bL, baseAlpha); v(bR, baseAlpha); v(mR, midAlpha);
                        v(bL, baseAlpha); v(mR, midAlpha); v(mL, midAlpha);
                        v(mL, midAlpha); v(mR, midAlpha); v(tip, 0);
                    };
                    const float inner = 52.0f;
                    for (int pass = 0; pass < 2; pass++)
                    {
                        int count = (pass == 0) ? 8 : 12;
                        for (int i = 0; i < count; i++)
                        {
                            float a = PI2 * ((float)i + 0.28f * Hash01(i, pass * 31 + 5u)) / (float)count + pass * 0.19f;
                            float halfAngle = (pass == 0 ? 0.055f : 0.016f) * (0.65f + 0.75f * Hash01(i, pass * 17 + 23u));
                            float len = (pass == 0 ? 380.0f : 480.0f) * (0.55f + 0.65f * Hash01(i, pass * 13 + 67u));
                            int baseAlpha = (int)(beamBase * (pass == 0 ? (6.0f + 8.0f * Hash01(i, 91u)) : (9.0f + 12.0f * Hash01(i, 97u))));
                            if (baseAlpha > 255) baseAlpha = 255;
                            shaft(a, halfAngle, inner, len, baseAlpha);
                        }
                    }
                    rlEnd();
                    EndBlendMode();
                    rlEnableBackfaceCulling();
                    rlEnableDepthMask();
                }
            }
        }

        // 2. Small moon (17-day orbit).
        if (BodyAboveHorizon(s.smallMoonDir))
        {
            float vis = Clamp01((s.smallMoonDir.y + 0.12f) / 0.15f) * (1.0f - 0.55f * s.daylight);
            float r = 27.0f;
            if (BodyInView(camera, s.smallMoonDir, std::atan(r * 1.9f / BodyDistance), aspect))
            {
                Vector3 p = BodyPosition(camera, s.smallMoonDir);
                unsigned char a = (unsigned char)(245 * vis);
                rlDisableDepthMask();
                DrawSphereEx(p, r * 1.9f, 12, 12, Color{ 170, 200, 255, (unsigned char)(24 * vis) });
                rlDrawRenderBatchActive(); // draw the glow now, with no depth write
                rlEnableDepthMask();

                // The lit and dark halves follow the sun, so the phase is real.
                Color moonLit = { 206, 216, 234, 255 };
                Color moonDark = { 12, 16, 30, 255 };
                DrawLitSphere(p, r, moonLit, moonDark, s.sunDir, 10, 20, a);
                // Craters: darker bumps on the near face.
                Color craterLit = { 160, 172, 196, 255 };
                DrawCrater(p, r, s.smallMoonDir, -0.34f, 0.24f, 0.20f, craterLit, moonDark, s.sunDir, a);
                DrawCrater(p, r, s.smallMoonDir, 0.30f, -0.28f, 0.15f, craterLit, moonDark, s.sunDir, a);
            }
        }

        // 3. Big moon (46-day orbit).
        if (BodyAboveHorizon(s.bigMoonDir))
        {
            float vis = Clamp01((s.bigMoonDir.y + 0.12f) / 0.15f) * (1.0f - 0.5f * s.daylight);
            float r = 60.0f;
            if (BodyInView(camera, s.bigMoonDir, std::atan(r * 1.8f / BodyDistance), aspect))
            {
                Vector3 p = BodyPosition(camera, s.bigMoonDir);
                unsigned char a = (unsigned char)(250 * vis);
                rlDisableDepthMask();
                DrawSphereEx(p, r * 1.8f, 14, 14, Color{ 190, 210, 255, (unsigned char)(26 * vis) });
                rlDrawRenderBatchActive(); // draw the glow now, with no depth write
                rlEnableDepthMask();
                Color moonLit = { 236, 226, 198, 255 };
                Color moonDark = { 12, 16, 30, 255 };
                DrawLitSphere(p, r, moonLit, moonDark, s.sunDir, 12, 24, a);
                Color craterLit = { 196, 184, 158, 255 };
                DrawCrater(p, r, s.bigMoonDir, -0.32f, 0.26f, 0.22f, craterLit, moonDark, s.sunDir, a);
                DrawCrater(p, r, s.bigMoonDir, 0.28f, -0.20f, 0.16f, craterLit, moonDark, s.sunDir, a);
                DrawCrater(p, r, s.bigMoonDir, 0.06f, 0.50f, 0.11f, craterLit, moonDark, s.sunDir, a);
            }
        }
    }

    Vector3 SunDirection(double worldTime)
    {
        return ComputeState(worldTime).sunDir;
    }

    float SunStrength(double worldTime)
    {
        return ComputeState(worldTime).daylight;
    }

    Color SunColor(double worldTime)
    {
        SkyState s = ComputeState(worldTime);
        // Warm orange light near the horizon, white light high in the sky.
        float warm = s.dusk * 0.9f;
        return Color{ 255, MixByte(255, 196, warm), MixByte(255, 150, warm), 255 };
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
