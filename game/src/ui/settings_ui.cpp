#include "settings_ui.h"
#include "ui.h"
#include "../systems/settings.h"
#include "../systems/input.h"
#include "../systems/audio.h"
#include "../systems/multiplayer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

static int g_rebindAction = -1; // action index being rebound, -1 = none
static bool g_captureWaitRelease = false; // ignore the click that opened the box

bool SettingsCapturingInput()
{
    return g_rebindAction >= 0;
}

static bool DrawSlider(Rectangle rect, float& value, float minValue, float maxValue)
{
    static float* dragging = nullptr;
    Vector2 p = PointerPos();
    Rectangle hitBox = { rect.x - 8.0f, rect.y - 12.0f, rect.width + 16.0f, rect.height + 24.0f };
    bool hovered = CheckCollisionPointRec(p, hitBox);

    float t = (value - minValue) / (maxValue - minValue);
    t = std::clamp(t, 0.0f, 1.0f);

    DrawRectangleRounded(rect, 0.5f, 8, Color{ 44, 54, 86, 255 });
    DrawRectangleRounded(Rectangle{ rect.x, rect.y, rect.width * t, rect.height }, 0.5f, 8, Color{ 110, 170, 250, 255 });
    float knobX = rect.x + rect.width * t;
    DrawCircle((int)knobX, (int)(rect.y + rect.height / 2.0f), hovered || dragging == &value ? 15.0f : 12.0f, Color{ 240, 246, 255, 255 });
    DrawCircleLines((int)knobX, (int)(rect.y + rect.height / 2.0f), 16.0f, Color{ 90, 130, 210, 255 });

    bool changed = false;
    if (hovered && PointerPressed())
    {
        dragging = &value;
        AudioPlay(GameSound::Click);
    }
    if (dragging == &value)
    {
        if (!PointerDown())
        {
            dragging = nullptr;
        }
        else
        {
            float newT = std::clamp((p.x - rect.x) / rect.width, 0.0f, 1.0f);
            float newValue = minValue + newT * (maxValue - minValue);
            if (std::fabs(newValue - value) > 0.0001f)
            {
                value = newValue;
                changed = true;
            }
        }
    }
    return changed;
}

static void ApplyVolumeSettings()
{
    Settings& s = GetSettings();
    AudioSetVolumes(s.masterVolume, s.effectsVolume);
}

void DrawSettingsOverlay(Game& game, int screenWidth, int screenHeight)
{
    Settings& settings = GetSettings();

    DrawRectangle(0, 0, screenWidth, screenHeight, Color{ 4, 8, 20, 205 });

    const int panelW = 1700;
    const int panelH = 980;
    Rectangle panel = { (float)((screenWidth - panelW) / 2), (float)((screenHeight - panelH) / 2), (float)panelW, (float)panelH };
    DrawPanelBox(panel, Color{ 22, 28, 48, 252 }, Styles::PanelBorder, 0.03f, 3.0f);

    DrawTextShadowed("Settings", (int)panel.x + 36, (int)panel.y + 24, 42, RAYWHITE);

    // ---- Left column: controls ----
    int leftX = (int)panel.x + 36;
    int listTop = (int)panel.y + 96;
    int rowH = 38;
    int labelW = 300;
    int keyX = leftX + labelW + 8;
    int keyW = 280;
    int padX = keyX + keyW + 14;
    int padW = 280;

    DrawText("Controls", leftX, listTop - 30, 26, Color{ 160, 190, 235, 255 });
    DrawText("Action", leftX, listTop, 18, Color{ 160, 175, 205, 255 });
    DrawText("Keyboard / Mouse", keyX, listTop, 18, Color{ 160, 175, 205, 255 });
    DrawText("Controller", padX, listTop, 18, Color{ 160, 175, 205, 255 });

    int y = listTop + 28;
    for (int i = 0; i < (int)GameAction::Count; i++)
    {
        GameAction action = (GameAction)i;
        bool rebinding = (g_rebindAction == i);

        DrawText(ActionLabel(action), leftX, y + 8, 21, Color{ 232, 238, 250, 255 });

        bool wantPad = rebinding && (g_rebindAction % 2 == 1);
        bool wantKey = rebinding && (g_rebindAction % 2 == 0);
        std::string keyLabel = wantKey ? "Press a key..." : InputCodeName(settings.key[i]);
        std::string padLabel = wantPad ? "Press a button..." : PadButtonName(settings.pad[i]);
        if (settings.key[i] < 0 && !wantKey) keyLabel = "Unbound";
        if (settings.pad[i] < 0 && !wantPad) padLabel = "Unbound";

        Rectangle keyRect = { (float)keyX, (float)y, (float)keyW, 32.0f };
        Rectangle padRect = { (float)padX, (float)y, (float)padW, 32.0f };
        Color kc = wantKey ? Color{ 245, 205, 130, 255 } : (settings.key[i] < 0 ? Color{ 120, 126, 138, 255 } : Color{ 214, 224, 240, 255 });
        Color pc = wantPad ? Color{ 245, 205, 130, 255 } : (settings.pad[i] < 0 ? Color{ 120, 126, 138, 255 } : Color{ 204, 220, 246, 255 });
        if (DrawUiButton(keyRect, keyLabel.c_str(), kc) && g_rebindAction < 0)
        {
            g_rebindAction = i * 2 + 0; // even = waiting for keyboard/mouse
            g_captureWaitRelease = true;
        }
        if (DrawUiButton(padRect, padLabel.c_str(), pc) && g_rebindAction < 0)
        {
            g_rebindAction = i * 2 + 1; // odd = waiting for a controller button
            g_captureWaitRelease = true;
        }
        y += rowH;
    }

    // Let the click that opened the box finish first, so it is not taken as
    // the new binding (for example "Mouse Left" for a mouse click).
    if (g_captureWaitRelease && !PointerDown())
        g_captureWaitRelease = false;

    // Handle the key/button capture for a rebind.
    if (g_rebindAction >= 0 && !g_captureWaitRelease)
    {
        int actionIndex = g_rebindAction / 2;
        int code = -1;
        int result = CaptureControl(code);
        if (result == 3)
        {
            g_rebindAction = -1; // Esc cancels, old binding stays
        }
        else if (result == 1)
        {
            // Keyboard or mouse button. Clear the same code from other actions.
            settings.key[actionIndex] = code;
            for (int i = 0; i < (int)GameAction::Count; i++)
                if (i != actionIndex && settings.key[i] == code)
                    settings.key[i] = -1;
            SaveSettings();
            g_rebindAction = -1;
            AudioPlay(GameSound::Click);
        }
        else if (result == 2)
        {
            if (code == GAMEPAD_BUTTON_MIDDLE_RIGHT)
            {
                g_rebindAction = -1; // Start is always pause; not a rebind
            }
            else
            {
                settings.pad[actionIndex] = code;
                for (int i = 0; i < (int)GameAction::Count; i++)
                    if (i != actionIndex && settings.pad[i] == code)
                        settings.pad[i] = -1;
                SaveSettings();
                g_rebindAction = -1;
                AudioPlay(GameSound::Click);
            }
        }
    }

    const char* hint = "Click a box, then press the new key or controller button. Esc cancels.";
    DrawText(hint, leftX, (int)panel.y + panelH - 96, 19, Color{ 170, 185, 215, 255 });
    const char* padHint = "Controller in menus: stick moves the cursor, A clicks, Start pauses. In a world: right stick looks around.";
    DrawText(padHint, leftX, (int)panel.y + panelH - 68, 18, Color{ 150, 170, 205, 255 });

    // ---- Right column: audio and game options ----
    int rightX = leftX + 900;
    int rightW = (int)panel.x + panelW - 36 - rightX;
    int ry = listTop - 30;
    DrawText("Sound and game", rightX, ry, 26, Color{ 160, 190, 235, 255 });
    ry += 44;

    auto DrawSliderRow = [&](const char* label, float& value, float minValue, float maxValue, bool percent) {
        DrawText(label, rightX, ry, 22, RAYWHITE);
        char buf[32];
        if (percent)
            std::snprintf(buf, sizeof(buf), "%d%%", (int)std::lround(value * 100.0f));
        else
            std::snprintf(buf, sizeof(buf), "%.2fx", value);
        DrawText(buf, rightX + rightW - MeasureText(buf, 22), ry, 22, Color{ 180, 200, 235, 255 });
        ry += 34;
        Rectangle slider = { (float)rightX, (float)ry, (float)rightW, 14.0f };
        if (DrawSlider(slider, value, minValue, maxValue))
        {
            ApplyVolumeSettings();
            SaveSettings();
        }
        ry += 36;
    };

    DrawSliderRow("Master volume", settings.masterVolume, 0.0f, 1.0f, true);
    DrawSliderRow("Effects volume", settings.effectsVolume, 0.0f, 1.0f, true);
    DrawSliderRow("Mouse and stick sensitivity", settings.mouseSensitivity, 0.25f, 3.0f, false);

    ry += 6;

    // Video: frame limit and VSync.
    DrawText("Max FPS", rightX, ry, 22, RAYWHITE);
    ry += 32;
    {
        const char* fpsLabels[FpsOptionCount] = { "30", "60", "144", "240", "360", "Unlimited" };
        int fx = rightX;
        for (int i = 0; i < FpsOptionCount; i++)
        {
            bool selected = (settings.maxFps == FpsOptions[i]);
            int w = (FpsOptions[i] == 0) ? 150 : 84;
            Rectangle btn = { (float)fx, (float)ry, (float)w, 40.0f };
            Color col = selected ? Color{ 88, 190, 120, 255 } : Color{ 204, 220, 246, 255 };
            if (DrawUiButton(btn, fpsLabels[i], col))
            {
                settings.maxFps = FpsOptions[i];
                SaveSettings();
            }
            fx += w + 8;
        }
    }
    ry += 48;
    {
        Rectangle vsyncBtn = { (float)rightX, (float)ry, 380.0f, 40.0f };
        const char* vsyncLabel = settings.vsync ? "VSync: ON" : "VSync: OFF";
        if (DrawUiButton(vsyncBtn, vsyncLabel, settings.vsync ? Color{ 88, 190, 120, 255 } : Color{ 204, 220, 246, 255 }))
        {
            settings.vsync = !settings.vsync;
            SaveSettings();
        }
        ry += 48;
        DrawText("VSync matches the screen. Turn it on, restart the game, then it is active.", rightX, ry, 16, Color{ 165, 182, 214, 255 });
        ry += 40;
    }

    // Host port.
    DrawText("Host port", rightX, ry, 22, RAYWHITE);
    char portText[32];
    std::snprintf(portText, sizeof(portText), "%d", settings.hostPort);
    std::string portLabel = std::string("Port ") + portText + (MultiplayerPort() == settings.hostPort ? "" : " (applies next host)");
    DrawText(portLabel.c_str(), rightX, ry + 30, 19, Color{ 180, 200, 235, 255 });
    ry += 58;
    int bx = rightX;
    const int portSteps[4] = { -100, -10, 10, 100 };
    const char* portStepLabels[4] = { "-100", "-10", "+10", "+100" };
    for (int b = 0; b < 4; b++)
    {
        Rectangle btn = { (float)bx, (float)ry, 96.0f, 40.0f };
        if (DrawUiButton(btn, portStepLabels[b], Color{ 204, 220, 246, 255 }))
        {
            settings.hostPort = std::clamp(settings.hostPort + portSteps[b], 1024, 65535);
            SaveSettings();
        }
        bx += 104;
    }
    ry += 58;

    // Host handoff default.
    DrawText("When you host a world", rightX, ry, 22, RAYWHITE);
    ry += 32;
    Rectangle keepBtn = { (float)rightX, (float)ry, 430.0f, 44.0f };
    if (DrawUiButton(keepBtn, settings.keepOpenAfterLeave ? "Keep world open when I leave: ON" : "Keep world open when I leave: OFF",
        settings.keepOpenAfterLeave ? Color{ 88, 190, 120, 255 } : Color{ 204, 220, 246, 255 }))
    {
        settings.keepOpenAfterLeave = !settings.keepOpenAfterLeave;
        if (game.hostingWorld)
            game.mpKeepOpen = settings.keepOpenAfterLeave;
        SaveSettings();
    }
    ry += 54;
    DrawText("ON: another player becomes the host.", rightX, ry, 17, Color{ 165, 182, 214, 255 });
    ry += 26;
    DrawText("The world stays open for new players.", rightX, ry, 17, Color{ 165, 182, 214, 255 });
    ry += 26;
    DrawText("OFF: the world closes when you leave.", rightX, ry, 17, Color{ 165, 182, 214, 255 });
    ry += 34;

    Rectangle resetBtn = { (float)rightX, (float)ry, 240.0f, 42.0f };
    if (DrawUiButton(resetBtn, "Reset controls", Color{ 240, 220, 170, 255 }))
    {
        SettingsResetControls();
        SaveSettings();
    }
    Rectangle resetAllBtn = { (float)(rightX + 254), (float)ry, 210.0f, 42.0f };
    if (DrawUiButton(resetAllBtn, "Reset everything", Color{ 240, 190, 170, 255 }))
    {
        SettingsResetDefaults();
        SaveSettings();
        ApplyVolumeSettings();
        if (game.hostingWorld)
            game.mpKeepOpen = settings.keepOpenAfterLeave;
    }

    // ---- Done ----
    Rectangle doneBtn = { panel.x + panelW - 220, panel.y + panelH - 78, 180.0f, 48.0f };
    bool closeClicked = DrawUiButton(doneBtn, "Done", Color{ 96, 200, 140, 255 });
    if (g_rebindAction < 0 && closeClicked)
    {
        SaveSettings();
        game.settingsOpen = false;
    }
}
