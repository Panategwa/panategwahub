#include "audio.h"
#include "raylib.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

static Sound g_sounds[20];
static bool g_custom[20] = {};
static float g_baseVolume[20] = {};
static bool g_ready = false;
static float g_master = 0.8f;
static float g_effects = 0.8f;

// File names in the sounds folder, in the same order as GameSound.
static const char* const SOUND_FILES[] = {
    "click", "pickup", "craft", "place", "break", "chop", "chat", "step",
    "jump", "land", "deny", "join", "leave", "drink", "eat", "hurt", "heartbeat"
};
static const float SOUND_VOLUMES[] = {
    0.35f, 0.5f, 0.5f, 0.6f, 0.65f, 0.65f, 0.4f, 0.22f,
    0.4f, 0.5f, 0.45f, 0.45f, 0.4f, 0.45f, 0.5f, 0.5f, 0.75f
};

static const int AUDIO_RATE = 44100;
static const float AUDIO_PI = 3.14159265f;

template <typename F>
static Sound BuildSound(float seconds, float baseVolume, F sample)
{
    int count = (int)(seconds * (float)AUDIO_RATE);
    if (count <= 0) count = 1;
    std::vector<short> data((size_t)count);
    for (int i = 0; i < count; i++)
    {
        float t = (float)i / (float)AUDIO_RATE;
        float u = (float)i / (float)count; // 0..1 through the sound
        float v = sample(t, u);
        v = std::clamp(v, -1.0f, 1.0f);
        data[(size_t)i] = (short)(v * 30000.0f);
    }
    Wave wave{};
    wave.frameCount = (unsigned int)count;
    wave.sampleRate = (unsigned int)AUDIO_RATE;
    wave.sampleSize = 16;
    wave.channels = 1;
    wave.data = data.data();
    Sound sound = LoadSoundFromWave(wave); // raylib copies the samples
    SetSoundVolume(sound, baseVolume);
    return sound;
}

static float Noise(unsigned int& seed)
{
    seed = seed * 1664525u + 1013904223u;
    return ((float)((seed >> 8) & 0xFFFF) / 32768.0f) - 1.0f;
}

void AudioSetVolumes(float master, float effects)
{
    g_master = std::clamp(master, 0.0f, 1.0f);
    g_effects = std::clamp(effects, 0.0f, 1.0f);
    if (g_ready)
        SetMasterVolume(g_master * g_effects);
}

// Folder for custom sound effects. In an installed multi-version setup the
// shared Game\\sounds folder is used, so custom sounds work in every version.
static std::filesystem::path GetSoundsDirectory()
{
    namespace fs = std::filesystem;
    fs::path appDirectory = GetApplicationDirectory();
    if (appDirectory.parent_path().filename() == "versions")
    {
        fs::path shared = appDirectory.parent_path().parent_path() / "sounds";
        std::error_code error;
        if (fs::exists(shared, error))
            return shared;
    }
    return appDirectory / "sounds";
}

static bool TryLoadCustomSound(const char* name, Sound& out)
{
    namespace fs = std::filesystem;
    std::error_code error;
    fs::path directory = GetSoundsDirectory();
    if (!fs::exists(directory, error))
        return false;

    const char* extensions[] = { ".wav", ".ogg", ".mp3" };
    for (const char* extension : extensions)
    {
        fs::path path = directory / (std::string(name) + extension);
        if (!fs::is_regular_file(path, error))
            continue;
        Sound sound = LoadSound(path.string().c_str());
        if (IsSoundValid(sound))
        {
            out = sound;
            return true;
        }
    }
    return false;
}

void AudioInit()
{
    if (g_ready) return;
    InitAudioDevice();
    if (!IsAudioDeviceReady())
        return;

    unsigned int seed = 12345u;

    // Click: short bright tick.
    g_sounds[(int)GameSound::Click] = BuildSound(0.045f, 0.35f, [](float t, float) {
        return std::sin(2.0f * AUDIO_PI * 880.0f * t) * (1.0f - t / 0.045f);
    });

    // Pickup: quick rising two-tone (amount is handled by repeated pickup calls).
    g_sounds[(int)GameSound::Pickup] = BuildSound(0.16f, 0.5f, [](float t, float u) {
        float f = 520.0f + 520.0f * u;
        return std::sin(2.0f * AUDIO_PI * f * t) * (1.0f - u);
    });

    // Craft: three rising notes.
    g_sounds[(int)GameSound::Craft] = BuildSound(0.34f, 0.5f, [](float t, float u) {
        int note = (int)(u * 3.0f); if (note > 2) note = 2;
        float f = note == 0 ? 523.0f : note == 1 ? 659.0f : 784.0f;
        float local = u * 3.0f - (float)note;
        float env = std::sin(AUDIO_PI * std::min(1.0f, local * 1.3f)) * (1.0f - local * 0.4f);
        return (std::sin(2.0f * AUDIO_PI * f * t) + 0.35f * std::sin(4.0f * AUDIO_PI * f * t)) * env * 0.7f;
    });

    // Place: soft low thud.
    g_sounds[(int)GameSound::Place] = BuildSound(0.13f, 0.6f, [&seed](float t, float u) {
        float thud = std::sin(2.0f * AUDIO_PI * (150.0f - 70.0f * u) * t);
        float grit = Noise(seed) * 0.35f * (1.0f - u * 2.0f);
        return (thud * 0.8f + grit) * (1.0f - u);
    });

    // Break: burst of noise with a falling knock.
    g_sounds[(int)GameSound::Break] = BuildSound(0.24f, 0.65f, [&seed](float t, float u) {
        float env = 1.0f - u;
        float grit = Noise(seed) * env;
        float knock = std::sin(2.0f * AUDIO_PI * (190.0f - 120.0f * u) * t) * env;
        return grit * 0.6f + knock * 0.6f;
    });

    // Chop: sharper, woodier crack.
    g_sounds[(int)GameSound::Chop] = BuildSound(0.2f, 0.65f, [&seed](float t, float u) {
        float env = std::pow(1.0f - u, 1.6f);
        float crack = Noise(seed) * env;
        float wood = std::sin(2.0f * AUDIO_PI * 320.0f * t) * std::sin(2.0f * AUDIO_PI * 90.0f * t) * env;
        return crack * 0.55f + wood * 0.5f;
    });

    // Chat blip.
    g_sounds[(int)GameSound::Chat] = BuildSound(0.09f, 0.4f, [](float t, float u) {
        return (std::sin(2.0f * AUDIO_PI * 920.0f * t) + 0.3f * std::sin(2.0f * AUDIO_PI * 1380.0f * t)) * (1.0f - u);
    });

    // Footstep: quiet short crunch.
    g_sounds[(int)GameSound::Step] = BuildSound(0.07f, 0.22f, [&seed](float t, float u) {
        float env = std::sin(AUDIO_PI * u) * (1.0f - u * 0.5f);
        return (Noise(seed) * 0.7f + std::sin(2.0f * AUDIO_PI * 110.0f * t) * 0.4f) * env;
    });

    // Jump: quick upward sweep.
    g_sounds[(int)GameSound::Jump] = BuildSound(0.14f, 0.4f, [](float t, float u) {
        float f = 280.0f + 300.0f * u;
        return std::sin(2.0f * AUDIO_PI * f * t) * (1.0f - u);
    });

    // Land: dull thump.
    g_sounds[(int)GameSound::Land] = BuildSound(0.12f, 0.5f, [&seed](float t, float u) {
        float thud = std::sin(2.0f * AUDIO_PI * (110.0f - 40.0f * u) * t);
        return (thud * 0.8f + Noise(seed) * 0.3f) * (1.0f - u);
    });

    // Deny: two low buzzes.
    g_sounds[(int)GameSound::Deny] = BuildSound(0.24f, 0.45f, [](float t, float u) {
        float local = u * 2.0f;
        int part = (int)local; if (part > 1) part = 1;
        float p = local - (float)part;
        float square = std::sin(2.0f * AUDIO_PI * 196.0f * t) > 0.0f ? 1.0f : -1.0f;
        return square * 0.5f * (1.0f - p) * (p < 0.85f ? 1.0f : 0.0f);
    });

    // Join: friendly two-note rise.
    g_sounds[(int)GameSound::Join] = BuildSound(0.24f, 0.45f, [](float t, float u) {
        float f = u < 0.5f ? 659.0f : 988.0f;
        float local = u < 0.5f ? u * 2.0f : u * 2.0f - 1.0f;
        return std::sin(2.0f * AUDIO_PI * f * t) * (1.0f - local) * 0.8f;
    });

    // Leave: two-note fall.
    g_sounds[(int)GameSound::Leave] = BuildSound(0.24f, 0.4f, [](float t, float u) {
        float f = u < 0.5f ? 659.0f : 440.0f;
        float local = u < 0.5f ? u * 2.0f : u * 2.0f - 1.0f;
        return std::sin(2.0f * AUDIO_PI * f * t) * (1.0f - local) * 0.7f;
    });

    // Drink: three soft water gulps (falling bubbles).
    g_sounds[(int)GameSound::Drink] = BuildSound(0.26f, 0.45f, [](float t, float u) {
        float local = u * 3.0f;
        int part = (int)local; if (part > 2) part = 2;
        float p = local - (float)part;
        float f = (620.0f - 150.0f * (float)part) * (1.0f + 0.6f * p);
        return std::sin(2.0f * AUDIO_PI * f * t) * std::sin(AUDIO_PI * p) * 0.7f;
    });

    // Eat: two short crunching bites.
    g_sounds[(int)GameSound::Eat] = BuildSound(0.2f, 0.5f, [&seed](float t, float u) {
        float local = u * 2.0f;
        int part = (int)local; if (part > 1) part = 1;
        float p = local - (float)part;
        float env = std::pow(1.0f - p, 2.0f);
        float f = part == 0 ? 260.0f : 210.0f;
        return (Noise(seed) * 0.6f + std::sin(2.0f * AUDIO_PI * f * t) * 0.3f) * env;
    });

    // Hurt: low falling tone when health runs out.
    g_sounds[(int)GameSound::Hurt] = BuildSound(0.32f, 0.5f, [](float t, float u) {
        float f = 220.0f - 140.0f * u;
        float square = std::sin(2.0f * AUDIO_PI * f * t) > 0.0f ? 1.0f : -1.0f;
        return (square * 0.4f + std::sin(2.0f * AUDIO_PI * f * t) * 0.5f) * (1.0f - u);
    });

    // Heartbeat: two low thumps (lub-dub), about half a second long.
    g_sounds[(int)GameSound::Heartbeat] = BuildSound(0.55f, 0.75f, [](float t, float) {
        auto thump = [t](float start, float amp) {
            float lt = t - start;
            if (lt < 0.0f || lt > 0.22f) return 0.0f;
            float env = std::exp(-lt * 16.0f) * (1.0f - lt / 0.24f);
            float body = std::sin(2.0f * AUDIO_PI * (62.0f - 26.0f * lt) * lt);
            float knock = 0.35f * std::sin(2.0f * AUDIO_PI * 104.0f * lt);
            return (body + knock) * env * amp;
        };
        return thump(0.02f, 1.0f) + thump(0.30f, 0.62f);
    });

    // Custom sound files override the generated sounds. Missing files keep the
    // built-in sound, so the game always has effects.
    const int soundCount = (int)(sizeof(SOUND_FILES) / sizeof(SOUND_FILES[0]));
    for (int i = 0; i < soundCount; i++)
    {
        g_baseVolume[i] = SOUND_VOLUMES[i];
        Sound custom{};
        if (TryLoadCustomSound(SOUND_FILES[i], custom))
        {
            UnloadSound(g_sounds[i]);
            g_sounds[i] = custom;
            g_custom[i] = true;
        }
        SetSoundVolume(g_sounds[i], g_baseVolume[i]);
    }

    g_ready = true;
    SetMasterVolume(g_master * g_effects);
}

void AudioShutdown()
{
    if (!g_ready) return;
    for (int i = 0; i < (int)(sizeof(g_sounds) / sizeof(g_sounds[0])); i++)
    {
        UnloadSound(g_sounds[i]);
        g_custom[i] = false;
    }
    g_ready = false;
    CloseAudioDevice();
}

void AudioPlay(GameSound sound)
{
    if (!g_ready) return;
    int index = (int)sound;
    Sound& s = g_sounds[index];
    SetSoundVolume(s, g_baseVolume[index]);
    if (sound == GameSound::Step)
    {
        // Small pitch change per step so walking does not sound robotic.
        static unsigned int stepSeed = 777u;
        stepSeed = stepSeed * 1664525u + 1013904223u;
        SetSoundPitch(s, 0.88f + (float)((stepSeed >> 16) & 0xFF) / 255.0f * 0.28f);
    }
    PlaySound(s);
}

void AudioPlayHeartbeat(float strength)
{
    if (!g_ready) return;
    float s = std::clamp(strength, 0.0f, 1.0f);
    Sound& beat = g_sounds[(int)GameSound::Heartbeat];
    SetSoundVolume(beat, 0.28f + 0.62f * s);
    SetSoundPitch(beat, 0.92f + 0.16f * s);
    PlaySound(beat);
}
