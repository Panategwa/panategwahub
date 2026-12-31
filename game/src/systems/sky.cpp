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
    const float SunRadius = 46.0f;
    const float SmallMoonRadius = 27.0f;
    const float BigMoonRadius = 60.0f;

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
        float eclipse; // 0 = no eclipse, 1 = the sun is fully covered
    };

    // Area of the sun disk covered by a moon disk, as a fraction of the sun
    // disk. All values are angles in radians.
    float DiskCoverage(float sunR, float moonR, float sep)
    {
        if (sep >= sunR + moonR) return 0.0f;
        if (sep + sunR <= moonR) return 1.0f;      // total eclipse
        if (sep + moonR <= sunR)
        {
            float r = moonR / sunR;                // annular eclipse: dark centre
            return r * r;
        }
        float d = sep;
        float a1 = std::acos((d * d + sunR * sunR - moonR * moonR) / (2.0f * d * sunR));
        float a2 = std::acos((d * d + moonR * moonR - sunR * sunR) / (2.0f * d * moonR));
        float rad = (-d + sunR + moonR) * (d + sunR - moonR) * (d - sunR + moonR) * (d + sunR + moonR);
        float area = sunR * sunR * a1 + moonR * moonR * a2 - 0.5f * std::sqrt(rad > 0.0f ? rad : 0.0f);
        float cover = area / (PI * sunR * sunR);
        return cover < 0.0f ? 0.0f : (cover > 1.0f ? 1.0f : cover);
    }

    float EclipseFor(Vector3 sunDir, Vector3 moonDir, float moonRadius)
    {
        float d = Vector3DotProduct(sunDir, moonDir);
        if (d > 1.0f) d = 1.0f;
        if (d < -1.0f) d = -1.0f;
        float sep = std::acos(d);
        float sunAng = std::atan(SunRadius / BodyDistance);
        float moonAng = std::atan(moonRadius / BodyDistance);
        return DiskCoverage(sunAng, moonAng, sep);
    }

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

        // Big moon: one orbit every 46 days. Its path is a little wider than
        // before so it can line up with the sun for a total solar eclipse.
        double bigTurns = worldTime / ((double)Sky::BigMoonDays * Sky::DayLength);
        float bigAngle = (float)(bigTurns - std::floor(bigTurns)) * PI2 + 2.4f;
        s.bigMoonDir = Vector3Normalize(Vector3{ std::cos(bigAngle), std::sin(bigAngle) * 0.88f, 0.33f });

        s.daylight = Smooth(-0.12f, 0.18f, s.sunDir.y);
        s.night = 1.0f - s.daylight;
        s.dusk = Clamp01(1.0f - std::fabs(s.sunDir.y) / 0.30f);

        // Solar eclipse: either moon can cover part or all of the sun disk.
        float cover = std::max(EclipseFor(s.sunDir, s.smallMoonDir, SmallMoonRadius),
                               EclipseFor(s.sunDir, s.bigMoonDir, BigMoonRadius));
        s.eclipse = Clamp01(cover) * Smooth(-0.02f, 0.08f, s.sunDir.y);
        return s;
    }

    // Projects a world direction into screen space for the 90 degree camera.
    bool ProjectDirection(Vector3 dir, const Player& player, int sw, int sh, float& sx, float& sy)
    {
        // Exact camera basis, the same one the scene camera uses. The flat
        // angle form before was only right at zero pitch.
        float cp = std::cos(player.pitch);
        Vector3 forward = { cp * std::sin(player.yaw), std::sin(player.pitch), cp * std::cos(player.yaw) };
        Vector3 right = Vector3Normalize(Vector3CrossProduct(forward, Vector3{ 0.0f, 1.0f, 0.0f }));
        Vector3 up = Vector3CrossProduct(right, forward);
        float along = Vector3DotProduct(dir, forward);
        if (along <= 0.08f) return false;
        float xc = Vector3DotProduct(dir, right) / along;
        float yc = Vector3DotProduct(dir, up) / along;

        float aspect = (float)sw / (float)sh;
        float tanHalfY = std::tan(45.0f * DEG2RAD);
        float tanHalfX = tanHalfY * aspect;
        sx = (float)sw * 0.5f + (xc / tanHalfX) * ((float)sw * 0.5f);
        sy = (float)sh * 0.5f - (yc / tanHalfY) * ((float)sh * 0.5f);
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
        // An eclipse pulls the sky toward a deep twilight blue.
        c = MixColor(c, Color{ 9, 13, 32, 255 }, s.eclipse * 0.82f);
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
        zenith = MixColor(zenith, zenithNight, s.eclipse * 0.85f);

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
        // An eclipse makes the day dark like late dusk.
        float dark = std::max(s.night, s.eclipse * 0.88f);
        if (dark > 0.01f)
        {
            int a = (int)(150.0f * dark);
            DrawRectangle(0, 0, sw, sh, Color{ 8, 14, 38, (unsigned char)(a > 255 ? 255 : a) });
        }
        if (s.dusk > 0.01f)
        {
            int a = (int)(46.0f * s.dusk);
            DrawRectangle(0, 0, sw, sh, Color{ 255, 128, 62, (unsigned char)(a > 255 ? 255 : a) });
        }

        // 2. Stars: fixed places in the sky. Only stars in the view are drawn.
        if (dark > 0.05f)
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
                int a = (int)(215.0f * dark * twinkle);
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
                // The sun and its glow do not write depth. That keeps the sun
                // behind the land, but lets a moon in front of the sun draw
                // over it for a solar eclipse.
                rlDisableDepthMask();
                DrawSphereEx(p, 72.0f, 12, 12, Color{ 255, 214, 130, (unsigned char)(30 * vis) });
                DrawSphereEx(p, 58.0f, 14, 14, Color{ 255, 226, 150, (unsigned char)(66 * vis) });
                DrawSphereEx(p, 46.0f, 20, 20, Color{ sunColor.r, sunColor.g, sunColor.b, (unsigned char)(255 * vis) });
                rlDrawRenderBatchActive(); // draw the sun now, with no depth write
                rlEnableDepthMask();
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
                // During an eclipse the moon is a solid black disk over the sun.
                if (EclipseFor(s.sunDir, s.smallMoonDir, r) > 0.01f) vis = 1.0f;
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
                // During an eclipse the moon is a solid black disk over the sun.
                if (EclipseFor(s.sunDir, s.bigMoonDir, r) > 0.01f) vis = 1.0f;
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
        // An eclipse removes most of the sun light from the land.
        float dim = 1.0f - 0.72f * s.eclipse;
        return Color{
            MixByte(0, 255, dim),
            MixByte(0, MixByte(255, 196, warm), dim),
            MixByte(0, MixByte(255, 150, warm), dim),
            255
        };
    }

    float EclipseStrength(double worldTime)
    {
        return ComputeState(worldTime).eclipse;
    }

    void DrawEclipseCasters(double worldTime, Vector3 center)
    {
        SkyState s = ComputeState(worldTime);
        if (s.sunDir.y <= 0.04f)
            return;

        auto Cast = [&](Vector3 moonDir, float moonRadius)
        {
            if (EclipseFor(s.sunDir, moonDir, moonRadius) <= 0.005f)
                return;
            // The sphere sits between the sun and the player, close enough to
            // fit inside the shadow map around the player. Its size gives the
            // same sky angle as the moon at BodyDistance, so the shadow on the
            // ground is about the size of the moon's disk.
            const float D = 110.0f;
            Vector3 p = Vector3Add(center, Vector3Scale(moonDir, D));
            float r = D * (moonRadius / BodyDistance);
            DrawSphereEx(p, r, 20, 18, WHITE);
        };
        Cast(s.smallMoonDir, SmallMoonRadius);
        Cast(s.bigMoonDir, BigMoonRadius);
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
