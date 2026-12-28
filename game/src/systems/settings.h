#pragma once
#include "raylib.h"

// Every control the player can use in a world. One keyboard/mouse code and one
// controller button are stored for each action.
enum class GameAction
{
    MoveForward,
    MoveBack,
    MoveLeft,
    MoveRight,
    Jump,
    Sprint,
    Interact,
    BuildPreview,
    Craft,
    Map,
    Chat,
    Players,
    Inventory,
    UseItem,
    BreakItem,
    Eat,
    HotbarNext,
    HotbarPrev,
    Crouch,
    Count
};

// Input codes: -1 = unbound, 0.. = keyboard key, 1000 + n = mouse button n.
inline const int INPUT_MOUSE_BASE = 1000;

struct Settings
{
    int key[(int)GameAction::Count];
    int pad[(int)GameAction::Count];
    float mouseSensitivity = 1.0f; // 0.25 .. 3.0
    float masterVolume = 0.8f;     // 0 .. 1
    float effectsVolume = 0.8f;    // 0 .. 1
    int hostPort = 47777;          // TCP port used when hosting a world
    bool keepOpenAfterLeave = true; // hand the world to another player on leave
    int maxFps = 60;               // frame limit: 30, 60, 144, 240, 360 or 0 = unlimited
    bool vsync = false;            // sync frames to the monitor (applies on next launch)
};

// Frame limit choices shown in Settings. 0 means unlimited.
inline const int FpsOptions[] = { 30, 60, 144, 240, 360, 0 };
inline const int FpsOptionCount = 6;
inline bool IsValidFpsOption(int fps)
{
    for (int i = 0; i < FpsOptionCount; i++)
        if (FpsOptions[i] == fps) return true;
    return false;
}

Settings& GetSettings();
void SettingsResetDefaults();
void SettingsResetControls(); // keys, controller buttons and sensitivity only
void LoadSettings();
void SaveSettings();

// "Move forward", "Jump", ...
const char* ActionLabel(GameAction action);
