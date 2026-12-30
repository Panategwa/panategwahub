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
static int g_tab = 0; // 0 = Video, 1 = Controls, 2 = Audio, 3 = Game

bool SettingsCapturingInput()
{
    return g_rebindAction >= 0;
}

static bool DrawSlider(Rectangle rect, float& value, float minValue, float maxValue)
{
    static float* dragging = nullptr;
    Vector2 p = PointerPos();
    Rectangle hitBox = { rect.x - 10.0f, rect.y - 16.0f, rect.width + 20.0f, rect.height + 32.0f };
    bool hovered = CheckCollisionPointRec(p, hitBox);

    float t = (value - minValue) / (maxValue - minValue);
    t = std::clamp(t, 0.0f, 1.0f);

    DrawRectangleRounded(rect, 0.5f, 8, Color{ 44, 54, 86, 255 });
    DrawRectangleRounded(Rectangle{ rect.x, rect.y, rect.width * t, rect.height }, 0.5f, 8, Color{ 110, 170, 250, 255 });
    float knobX = rect.x + rect.width * t;
    float knobY = rect.y + rect.height / 2.0f;
    DrawCircle((int)knobX, (int)knobY, hovered || dragging == &value ? 19.0f : 15.0f, Color{ 240, 246, 255, 255 });
    DrawCircleLines((int)knobX, (int)knobY, 20.0f, Color{ 90, 130, 210, 255 });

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

    DrawRectangle(0, 0, screenWidth, screenHeight, Color{ 4, 8, 20, 210 });

    const int panelW = 1700;
    const int panelH = 980;
    Rectangle panel = { (float)((screenWidth - panelW) / 2), (float)((screenHeight - panelH) / 2), (float)panelW, (float)panelH };
    DrawPanelBox(panel, Color{ 22, 28, 48, 252 }, Styles::PanelBorder, 0.03f, 3.0f);

    int px = (int)panel.x;
    int py = (int)panel.y;
    int leftX = px + 44;

    DrawTextShadowed("Settings", leftX, py + 24, 48, RAYWHITE);

    // ---- Tabs: each group of settings lives on its own page ----
    const char* tabNames[4] = { "Video", "Controls", "Audio", "Game" };
    int tabX = leftX;
    const int tabY = py + 98;
    for (int i = 0; i < 4; i++)
    {
        Rectangle tab = { (float)tabX, (float)tabY, 250.0f, 60.0f };
        Color col = (g_tab == i) ? Color{ 110, 170, 250, 255 } : Color{ 204, 220, 246, 255 };
        if (DrawUiButton(tab, tabNames[i], col) && g_tab != i)
        {
            g_tab = i;
            g_rebindAction = -1;
        }
        tabX += 262;
    }

    // Thin divider under the tabs.
    DrawRectangle(leftX, tabY + 76, panelW - 88, 2, Color{ 70, 90, 130, 255 });

    const int contentTop = tabY + 104;
    const int contentW = panelW - 88;
    const int contentBottom = py + panelH - 110;
    (void)contentBottom;
    const Color headingColor = Color{ 160, 195, 245, 255 };
    const Color noteColor = Color{ 180, 195, 225, 255 };

    if (g_tab == 0)
    {
        // ---------------- Video ----------------
        DrawText("Video", leftX, contentTop, 36, headingColor);

        int y = contentTop + 78;
        DrawText("Max FPS", leftX, y, 30, RAYWHITE);
        DrawText("The frame limit. Lower it if the game feels hot or slow.", leftX, y + 40, 22, noteColor);
        y += 86;
        const char* fpsLabels[FpsOptionCount] = { "30", "60", "144", "240", "360", "Unlimited" };
        int fx = leftX;
        for (int i = 0; i < FpsOptionCount; i++)
        {
            bool selected = (settings.maxFps == FpsOptions[i]);
            int w = (FpsOptions[i] == 0) ? 200 : 120;
            Rectangle btn = { (float)fx, (float)y, (float)w, 60.0f };
            Color col = selected ? Color{ 88, 190, 120, 255 } : Color{ 204, 220, 246, 255 };
            if (DrawUiButton(btn, fpsLabels[i], col))
            {
                settings.maxFps = FpsOptions[i];
                SaveSettings();
            }
            fx += w + 14;
        }

        y += 130;
        DrawText("VSync", leftX, y, 30, RAYWHITE);
        DrawText("Matches the frame rate to your screen. Turn it on, then restart the game.", leftX, y + 40, 22, noteColor);
        y += 86;
        Rectangle vsyncBtn = { (float)leftX, (float)y, 440.0f, 60.0f };
        const char* vsyncLabel = settings.vsync ? "VSync: ON" : "VSync: OFF";
        if (DrawUiButton(vsyncBtn, vsyncLabel, settings.vsync ? Color{ 88, 190, 120, 255 } : Color{ 204, 220, 246, 255 }))
        {
            settings.vsync = !settings.vsync;
            SaveSettings();
        }
    }
    else if (g_tab == 1)
    {
        // ---------------- Controls ----------------
        // Two roomy columns: 10 actions on the left, the rest on the right.
        const int rowsPerColumn = 10;
        const int colW = 800;
        const int labelW = 240;
        const int keyW = 250;
        const int padW = 250;
        const int rowH = 60;
        const int listTop = contentTop + 42;

        for (int col = 0; col < 2; col++)
        {
            int cx = leftX + col * (colW + 12);
            int keyX = cx + labelW + 8;
            int padX = keyX + keyW + 14;

            DrawText("Action", cx, contentTop, 22, headingColor);
            DrawText("Keyboard / Mouse", keyX, contentTop, 22, headingColor);
            DrawText("Controller", padX, contentTop, 22, headingColor);

            for (int row = 0; row < rowsPerColumn; row++)
            {
                int i = col * rowsPerColumn + row;
                if (i >= (int)GameAction::Count)
                    break;
                GameAction action = (GameAction)i;
                bool rebinding = (g_rebindAction == i);
                int y = listTop + row * rowH;

                DrawText(ActionLabel(action), cx, y + 8, 24, Color{ 236, 240, 252, 255 });

                bool wantPad = rebinding && (g_rebindAction % 2 == 1);
                bool wantKey = rebinding && (g_rebindAction % 2 == 0);
                std::string keyLabel = wantKey ? "Press a key..." : InputCodeName(settings.key[i]);
                std::string padLabel = wantPad ? "Press a button..." : PadButtonName(settings.pad[i]);
                if (settings.key[i] < 0 && !wantKey) keyLabel = "Unbound";
                if (settings.pad[i] < 0 && !wantPad) padLabel = "Unbound";

                Rectangle keyRect = { (float)keyX, (float)y, (float)keyW, 46.0f };
                Rectangle padRect = { (float)padX, (float)y, (float)padW, 46.0f };
                Color kc = wantKey ? Color{ 245, 205, 130, 255 } : (settings.key[i] < 0 ? Color{ 130, 136, 150, 255 } : Color{ 214, 224, 240, 255 });
                Color pc = wantPad ? Color{ 245, 205, 130, 255 } : (settings.pad[i] < 0 ? Color{ 130, 136, 150, 255 } : Color{ 204, 220, 246, 255 });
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
            }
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

        DrawText("Click a box, then press the new key or controller button. Esc cancels.", leftX, py + panelH - 100, 22, noteColor);
        DrawText("In menus the left stick moves the cursor, A clicks, Start pauses. In a world the right stick looks around.", leftX, py + panelH - 68, 21, Color{ 165, 180, 210, 255 });
    }
    else if (g_tab == 2)
    {
        // ---------------- Audio ----------------
        DrawText("Audio", leftX, contentTop, 36, headingColor);

        int y = contentTop + 86;
        const int sliderW = 760;
        auto DrawSliderRow = [&](const char* label, float& value, float minValue, float maxValue, bool percent) {
            char buf[32];
            if (percent)
                std::snprintf(buf, sizeof(buf), "%d%%", (int)std::lround(value * 100.0f));
            else
                std::snprintf(buf, sizeof(buf), "%.2fx", value);
            DrawText(label, leftX, y, 30, RAYWHITE);
            DrawText(buf, leftX + sliderW - MeasureText(buf, 30), y, 30, Color{ 190, 210, 245, 255 });
            y += 48;
            Rectangle slider = { (float)leftX, (float)y, (float)sliderW, 18.0f };
            if (DrawSlider(slider, value, minValue, maxValue))
            {
                ApplyVolumeSettings();
                SaveSettings();
            }
            y += 92;
        };

        DrawSliderRow("Master volume", settings.masterVolume, 0.0f, 1.0f, true);
        DrawSliderRow("Effects volume", settings.effectsVolume, 0.0f, 1.0f, true);
        DrawSliderRow("Mouse and stick sensitivity", settings.mouseSensitivity, 0.25f, 3.0f, false);

        DrawText("The heartbeat, footsteps and crafting sounds use the effects volume.", leftX, y + 6, 22, noteColor);
        DrawText("The applied volume is master volume times effects volume.", leftX, y + 40, 22, noteColor);
    }
    else
    {
        // ---------------- Game ----------------
        DrawText("Game", leftX, contentTop, 36, headingColor);

        int y = contentTop + 80;
        DrawText("Host port", leftX, y, 30, RAYWHITE);
        DrawText("The network port used when you host a shared world.", leftX, y + 40, 22, noteColor);
        y += 84;
        char portText[32];
        std::snprintf(portText, sizeof(portText), "%d", settings.hostPort);
        std::string portLabel = std::string("Port ") + portText + (MultiplayerPort() == settings.hostPort ? "" : " (applies next host)");
        DrawText(portLabel.c_str(), leftX, y, 26, Color{ 190, 210, 245, 255 });
        y += 46;
        int bx = leftX;
        const int portSteps[4] = { -100, -10, 10, 100 };
        const char* portStepLabels[4] = { "-100", "-10", "+10", "+100" };
        for (int b = 0; b < 4; b++)
        {
            Rectangle btn = { (float)bx, (float)y, 130.0f, 56.0f };
            if (DrawUiButton(btn, portStepLabels[b], Color{ 204, 220, 246, 255 }))
            {
                settings.hostPort = std::clamp(settings.hostPort + portSteps[b], 1024, 65535);
                SaveSettings();
            }
            bx += 144;
        }
        y += 110;

        DrawText("When you host a world", leftX, y, 30, RAYWHITE);
        DrawText("ON: another player becomes the host, and the world stays open for new players.", leftX, y + 40, 22, noteColor);
        DrawText("OFF: the world closes when you leave.", leftX, y + 72, 22, noteColor);
        y += 116;
        Rectangle keepBtn = { (float)leftX, (float)y, 560.0f, 60.0f };
        if (DrawUiButton(keepBtn, settings.keepOpenAfterLeave ? "Keep world open when I leave: ON" : "Keep world open when I leave: OFF",
            settings.keepOpenAfterLeave ? Color{ 88, 190, 120, 255 } : Color{ 204, 220, 246, 255 }))
        {
            settings.keepOpenAfterLeave = !settings.keepOpenAfterLeave;
            if (game.hostingWorld)
                game.mpKeepOpen = settings.keepOpenAfterLeave;
            SaveSettings();
        }
        y += 110;

        Rectangle resetBtn = { (float)leftX, (float)y, 290.0f, 58.0f };
        if (DrawUiButton(resetBtn, "Reset controls", Color{ 240, 220, 170, 255 }))
        {
            SettingsResetControls();
            SaveSettings();
        }
        Rectangle resetAllBtn = { (float)(leftX + 306), (float)y, 270.0f, 58.0f };
        if (DrawUiButton(resetAllBtn, "Reset everything", Color{ 240, 190, 170, 255 }))
        {
            SettingsResetDefaults();
            SaveSettings();
            ApplyVolumeSettings();
            if (game.hostingWorld)
                game.mpKeepOpen = settings.keepOpenAfterLeave;
        }
    }

    // ---- Done ----
    Rectangle doneBtn = { panel.x + panelW - 250, panel.y + panelH - 88, 206.0f, 62.0f };
    bool closeClicked = DrawUiButton(doneBtn, "Done", Color{ 96, 200, 140, 255 });
    if (g_rebindAction < 0 && closeClicked)
    {
        SaveSettings();
        game.settingsOpen = false;
    }
}
