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
};

Settings& GetSettings();
void SettingsResetDefaults();
void SettingsResetControls(); // keys, controller buttons and sensitivity only
void LoadSettings();
void SaveSettings();

// "Move forward", "Jump", ...
const char* ActionLabel(GameAction action);
