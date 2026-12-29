#include "settings.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

static Settings g_settings;

static int MouseCode(int button) { return INPUT_MOUSE_BASE + button; }

static void SetDefaultKey(GameAction action, int code)
{
    g_settings.key[(int)action] = code;
}

static void SetDefaultPad(GameAction action, int button)
{
    g_settings.pad[(int)action] = button;
}

void SettingsResetDefaults()
{
    for (int i = 0; i < (int)GameAction::Count; i++)
    {
        g_settings.key[i] = -1;
        g_settings.pad[i] = -1;
    }

    SetDefaultKey(GameAction::MoveForward, KEY_W);
    SetDefaultKey(GameAction::MoveBack, KEY_S);
    SetDefaultKey(GameAction::MoveLeft, KEY_A);
    SetDefaultKey(GameAction::MoveRight, KEY_D);
    SetDefaultKey(GameAction::Jump, KEY_SPACE);
    SetDefaultKey(GameAction::Sprint, KEY_LEFT_CONTROL);
    SetDefaultKey(GameAction::Crouch, KEY_LEFT_SHIFT);
    SetDefaultKey(GameAction::Interact, KEY_E);
    SetDefaultKey(GameAction::BuildPreview, KEY_B);
    SetDefaultKey(GameAction::Craft, KEY_C);
    SetDefaultKey(GameAction::Map, KEY_M);
    SetDefaultKey(GameAction::Chat, KEY_T);
    SetDefaultKey(GameAction::Players, KEY_P);
    SetDefaultKey(GameAction::Inventory, KEY_TAB);
    SetDefaultKey(GameAction::UseItem, MouseCode(MOUSE_BUTTON_RIGHT));
    SetDefaultKey(GameAction::BreakItem, MouseCode(MOUSE_BUTTON_LEFT));
    SetDefaultKey(GameAction::Eat, KEY_F);

    SetDefaultPad(GameAction::Jump, GAMEPAD_BUTTON_RIGHT_FACE_DOWN);
    SetDefaultPad(GameAction::UseItem, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT);
    SetDefaultPad(GameAction::Interact, GAMEPAD_BUTTON_RIGHT_FACE_LEFT);
    SetDefaultPad(GameAction::Inventory, GAMEPAD_BUTTON_RIGHT_FACE_UP);
    SetDefaultPad(GameAction::BreakItem, GAMEPAD_BUTTON_LEFT_TRIGGER_1);
    SetDefaultPad(GameAction::Eat, GAMEPAD_BUTTON_RIGHT_THUMB);
    SetDefaultPad(GameAction::Sprint, GAMEPAD_BUTTON_RIGHT_TRIGGER_1);
    SetDefaultPad(GameAction::Crouch, GAMEPAD_BUTTON_LEFT_THUMB);
    SetDefaultPad(GameAction::BuildPreview, GAMEPAD_BUTTON_LEFT_TRIGGER_2);
    SetDefaultPad(GameAction::Craft, GAMEPAD_BUTTON_RIGHT_TRIGGER_2);
    SetDefaultPad(GameAction::Map, GAMEPAD_BUTTON_MIDDLE_LEFT);
    SetDefaultPad(GameAction::HotbarNext, GAMEPAD_BUTTON_LEFT_FACE_RIGHT);
    SetDefaultPad(GameAction::HotbarPrev, GAMEPAD_BUTTON_LEFT_FACE_LEFT);

    g_settings.mouseSensitivity = 1.0f;
    g_settings.masterVolume = 0.8f;
    g_settings.effectsVolume = 0.8f;
    g_settings.hostPort = 47777;
    g_settings.keepOpenAfterLeave = true;
    g_settings.maxFps = 60;
    g_settings.vsync = false;
}

Settings& GetSettings()
{
    return g_settings;
}

void SettingsResetControls()
{
    // Keep the audio, port and host options; reset only the input settings.
    Settings kept = g_settings;
    SettingsResetDefaults();
    g_settings.masterVolume = kept.masterVolume;
    g_settings.effectsVolume = kept.effectsVolume;
    g_settings.hostPort = kept.hostPort;
    g_settings.keepOpenAfterLeave = kept.keepOpenAfterLeave;
    g_settings.maxFps = kept.maxFps;
    g_settings.vsync = kept.vsync;
}

static std::string GetSettingsPath()
{
    return (std::filesystem::path(GetApplicationDirectory()) / "settings.cfg").string();
}

void LoadSettings()
{
    SettingsResetDefaults();

    std::ifstream in(GetSettingsPath());
    if (!in.is_open())
        return;

    std::string line;
    bool sawCrouchKey = false;
    while (std::getline(in, line))
    {
        if (line.empty() || line[0] == '#')
            continue;
        size_t eq = line.find('=');
        if (eq == std::string::npos)
            continue;
        std::string name = line.substr(0, eq);
        std::string value = line.substr(eq + 1);

        auto AsInt = [&]() -> int { return std::atoi(value.c_str()); };
        auto AsFloat = [&]() -> float { return (float)std::atof(value.c_str()); };

        if (name == "mouseSensitivity") g_settings.mouseSensitivity = std::clamp(AsFloat(), 0.25f, 3.0f);
        else if (name == "masterVolume") g_settings.masterVolume = std::clamp(AsFloat(), 0.0f, 1.0f);
        else if (name == "effectsVolume") g_settings.effectsVolume = std::clamp(AsFloat(), 0.0f, 1.0f);
        else if (name == "hostPort") g_settings.hostPort = std::clamp(AsInt(), 1024, 65535);
        else if (name == "keepOpenAfterLeave") g_settings.keepOpenAfterLeave = (AsInt() != 0);
        else if (name == "maxFps")
        {
            int fps = AsInt();
            g_settings.maxFps = IsValidFpsOption(fps) ? fps : 60;
        }
        else if (name == "vsync") g_settings.vsync = (AsInt() != 0);
        else if (name.rfind("key.", 0) == 0)
        {
            int index = std::atoi(name.substr(4).c_str());
            if (index >= 0 && index < (int)GameAction::Count)
            {
                g_settings.key[index] = AsInt();
                if (index == (int)GameAction::Crouch)
                    sawCrouchKey = true;
            }
        }
        else if (name.rfind("pad.", 0) == 0)
        {
            int index = std::atoi(name.substr(4).c_str());
            if (index >= 0 && index < (int)GameAction::Count) g_settings.pad[index] = AsInt();
        }
    }

    // Settings saved before Crouch existed still have Shift as the Sprint key.
    // Move Sprint to Ctrl (the new default) so Ctrl sprints and Shift crouches.
    if (!sawCrouchKey && g_settings.key[(int)GameAction::Sprint] == KEY_LEFT_SHIFT)
    {
        g_settings.key[(int)GameAction::Sprint] = KEY_LEFT_CONTROL;
        g_settings.key[(int)GameAction::Crouch] = KEY_LEFT_SHIFT;
        SaveSettings();
    }
}

void SaveSettings()
{
    std::ofstream out(GetSettingsPath());
    if (!out.is_open())
        return;

    out << "mouseSensitivity=" << g_settings.mouseSensitivity << "\n";
    out << "masterVolume=" << g_settings.masterVolume << "\n";
    out << "effectsVolume=" << g_settings.effectsVolume << "\n";
    out << "hostPort=" << g_settings.hostPort << "\n";
    out << "keepOpenAfterLeave=" << (g_settings.keepOpenAfterLeave ? 1 : 0) << "\n";
    out << "maxFps=" << g_settings.maxFps << "\n";
    out << "vsync=" << (g_settings.vsync ? 1 : 0) << "\n";
    for (int i = 0; i < (int)GameAction::Count; i++)
    {
        out << "key." << i << "=" << g_settings.key[i] << "\n";
        out << "pad." << i << "=" << g_settings.pad[i] << "\n";
    }
    out.close();
}

const char* ActionLabel(GameAction action)
{
    switch (action)
    {
        case GameAction::MoveForward: return "Move forward";
        case GameAction::MoveBack: return "Move back";
        case GameAction::MoveLeft: return "Move left";
        case GameAction::MoveRight: return "Move right";
        case GameAction::Jump: return "Jump";
        case GameAction::Sprint: return "Sprint";
        case GameAction::Crouch: return "Crouch / slide";
        case GameAction::Interact: return "Interact / gather / drink";
        case GameAction::BuildPreview: return "Build preview";
        case GameAction::Craft: return "Crafting";
        case GameAction::Map: return "Map";
        case GameAction::Chat: return "Chat";
        case GameAction::Players: return "Players and access";
        case GameAction::Inventory: return "Bag";
        case GameAction::UseItem: return "Use / place item";
        case GameAction::BreakItem: return "Break block or chop";
        case GameAction::Eat: return "Eat / drink item";
        case GameAction::HotbarNext: return "Next hotbar slot";
        case GameAction::HotbarPrev: return "Previous hotbar slot";
        default: return "";
    }
}
