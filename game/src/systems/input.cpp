#include "input.h"

#include <cctype>
#include <cmath>
#include <cstdio>

// The game is laid out on a fixed 1920x1080 canvas (see main.cpp).
static const int CANVAS_W = 1920;
static const int CANVAS_H = 1080;

static bool g_padMode = false;       // controller was used last
static bool g_cursorVisible = true;
static Vector2 g_virtualCursor = { 960.0f, 540.0f };
static float g_padLookX = 0.0f;
static float g_padLookY = 0.0f;
static float g_padMoveX = 0.0f;
static float g_padMoveY = 0.0f;

static float Axis(int axis)
{
    if (!IsGamepadAvailable(0))
        return 0.0f;
    float value = GetGamepadAxisMovement(0, axis);
    if (std::fabs(value) < 0.15f) value = 0.0f;
    return value;
}

static bool CodeActive(int code)
{
    if (code < 0) return false;
    if (code >= INPUT_MOUSE_BASE) return IsMouseButtonDown(code - INPUT_MOUSE_BASE);
    return IsKeyDown(code);
}

static bool CodeJustPressed(int code)
{
    if (code < 0) return false;
    if (code >= INPUT_MOUSE_BASE) return IsMouseButtonPressed(code - INPUT_MOUSE_BASE);
    return IsKeyPressed(code);
}

static bool PadJustPressed(int button)
{
    if (button < 0 || !IsGamepadAvailable(0)) return false;
    return IsGamepadButtonPressed(0, button);
}

void InputUpdate(float dt, bool cursorVisible)
{
    g_cursorVisible = cursorVisible;

    bool padActivity = false;
    bool mouseActivity = false;

    if (IsGamepadAvailable(0))
    {
        for (int b = 0; b <= GAMEPAD_BUTTON_RIGHT_THUMB; b++)
        {
            if (IsGamepadButtonPressed(0, b) || IsGamepadButtonDown(0, b))
            {
                padActivity = true;
                break;
            }
        }
        if (std::fabs(Axis(GAMEPAD_AXIS_LEFT_X)) > 0.0f || std::fabs(Axis(GAMEPAD_AXIS_LEFT_Y)) > 0.0f ||
            std::fabs(Axis(GAMEPAD_AXIS_RIGHT_X)) > 0.0f || std::fabs(Axis(GAMEPAD_AXIS_RIGHT_Y)) > 0.0f)
            padActivity = true;
    }

    Vector2 mouseDelta = GetMouseDelta();
    if (mouseDelta.x != 0.0f || mouseDelta.y != 0.0f ||
        IsMouseButtonDown(MOUSE_BUTTON_LEFT) || IsMouseButtonDown(MOUSE_BUTTON_RIGHT) || IsMouseButtonDown(MOUSE_BUTTON_MIDDLE))
        mouseActivity = true;

    if (padActivity && !mouseActivity)
        g_padMode = true;
    else if (mouseActivity)
        g_padMode = false;

    g_padMoveX = Axis(GAMEPAD_AXIS_LEFT_X);
    g_padMoveY = Axis(GAMEPAD_AXIS_LEFT_Y);

    if (!cursorVisible)
    {
        // In a world: right stick turns the camera, left stick moves the player.
        g_padLookX = Axis(GAMEPAD_AXIS_RIGHT_X);
        g_padLookY = Axis(GAMEPAD_AXIS_RIGHT_Y);
        return;
    }

    g_padLookX = 0.0f;
    g_padLookY = 0.0f;

    if (g_padMode && IsGamepadAvailable(0))
    {
        // Virtual cursor: left stick or the D-pad moves it.
        float dx = Axis(GAMEPAD_AXIS_LEFT_X);
        float dy = Axis(GAMEPAD_AXIS_LEFT_Y);
        if (Axis(GAMEPAD_AXIS_RIGHT_X) != 0.0f || Axis(GAMEPAD_AXIS_RIGHT_Y) != 0.0f)
        {
            dx = Axis(GAMEPAD_AXIS_RIGHT_X);
            dy = Axis(GAMEPAD_AXIS_RIGHT_Y);
        }
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_LEFT)) dx = -1.0f;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_RIGHT)) dx = 1.0f;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_UP)) dy = -1.0f;
        if (IsGamepadButtonDown(0, GAMEPAD_BUTTON_LEFT_FACE_DOWN)) dy = 1.0f;

        float speed = 1150.0f;
        g_virtualCursor.x += dx * speed * dt;
        g_virtualCursor.y += dy * speed * dt;
        if (g_virtualCursor.x < 0.0f) g_virtualCursor.x = 0.0f;
        if (g_virtualCursor.y < 0.0f) g_virtualCursor.y = 0.0f;
        if (g_virtualCursor.x > (float)CANVAS_W) g_virtualCursor.x = (float)CANVAS_W;
        if (g_virtualCursor.y > (float)CANVAS_H) g_virtualCursor.y = (float)CANVAS_H;
    }
    else
    {
        g_virtualCursor = GetMousePosition();
    }
}

bool ActionDown(GameAction action)
{
    const Settings& s = GetSettings();
    int index = (int)action;
    if (CodeActive(s.key[index])) return true;
    int pad = s.pad[index];
    if (pad >= 0 && IsGamepadAvailable(0) && IsGamepadButtonDown(0, pad)) return true;
    return false;
}

bool ActionPressed(GameAction action)
{
    const Settings& s = GetSettings();
    int index = (int)action;
    if (CodeJustPressed(s.key[index])) return true;
    return PadJustPressed(s.pad[index]);
}

bool PadConnected()
{
    return IsGamepadAvailable(0);
}

bool PadPausePressed()
{
    return IsGamepadAvailable(0) && IsGamepadButtonPressed(0, GAMEPAD_BUTTON_MIDDLE_RIGHT);
}

bool PadLook(float& lookX, float& lookY)
{
    lookX = g_padLookX;
    lookY = g_padLookY;
    return lookX != 0.0f || lookY != 0.0f;
}

float PadMoveX() { return g_padMoveX; }
float PadMoveY() { return g_padMoveY; }

Vector2 PointerPos()
{
    if (g_padMode && g_cursorVisible)
        return g_virtualCursor;
    return GetMousePosition();
}

static bool PadAPressed() { return g_padMode && PadJustPressed(GAMEPAD_BUTTON_RIGHT_FACE_DOWN); }
static bool PadADown() { return g_padMode && IsGamepadAvailable(0) && IsGamepadButtonDown(0, GAMEPAD_BUTTON_RIGHT_FACE_DOWN); }
static bool PadAReleased() { return g_padMode && IsGamepadAvailable(0) && IsGamepadButtonReleased(0, GAMEPAD_BUTTON_RIGHT_FACE_DOWN); }

bool PointerDown()
{
    return IsMouseButtonDown(MOUSE_BUTTON_LEFT) || PadADown();
}

bool PointerPressed()
{
    return IsMouseButtonPressed(MOUSE_BUTTON_LEFT) || PadAPressed();
}

bool PointerReleased()
{
    return IsMouseButtonReleased(MOUSE_BUTTON_LEFT) || PadAReleased();
}

int CaptureControl(int& code)
{
    code = -1;

    int key = GetKeyPressed();
    while (key != 0)
    {
        if (key == KEY_ESCAPE)
            return 3;
        code = key;
        return 1;
    }

    const int mouseButtons[] = { MOUSE_BUTTON_LEFT, MOUSE_BUTTON_RIGHT, MOUSE_BUTTON_MIDDLE, MOUSE_BUTTON_BACK, MOUSE_BUTTON_FORWARD };
    for (int b : mouseButtons)
    {
        if (IsMouseButtonPressed(b))
        {
            code = INPUT_MOUSE_BASE + b;
            return 1;
        }
    }

    if (IsGamepadAvailable(0))
    {
        for (int b = 0; b <= GAMEPAD_BUTTON_RIGHT_THUMB; b++)
        {
            if (IsGamepadButtonPressed(0, b))
            {
                code = b;
                return 2;
            }
        }
    }
    return 0;
}

const char* InputCodeName(int code)
{
    static char buffer[32];
    if (code < 0)
        return "Unbound";
    if (code >= INPUT_MOUSE_BASE)
    {
        switch (code - INPUT_MOUSE_BASE)
        {
            case MOUSE_BUTTON_LEFT: return "Mouse Left";
            case MOUSE_BUTTON_RIGHT: return "Mouse Right";
            case MOUSE_BUTTON_MIDDLE: return "Mouse Middle";
            case MOUSE_BUTTON_BACK: return "Mouse Back";
            case MOUSE_BUTTON_FORWARD: return "Mouse Forward";
            default: return "Mouse";
        }
    }
    switch (code)
    {
        case KEY_SPACE: return "Space";
        case KEY_LEFT_SHIFT: return "Left Shift";
        case KEY_RIGHT_SHIFT: return "Right Shift";
        case KEY_LEFT_CONTROL: return "Left Ctrl";
        case KEY_RIGHT_CONTROL: return "Right Ctrl";
        case KEY_LEFT_ALT: return "Left Alt";
        case KEY_TAB: return "Tab";
        case KEY_ENTER: return "Enter";
        case KEY_BACKSPACE: return "Backspace";
        case KEY_UP: return "Up";
        case KEY_DOWN: return "Down";
        case KEY_LEFT: return "Left";
        case KEY_RIGHT: return "Right";
        case KEY_COMMA: return ",";
        case KEY_PERIOD: return ".";
        case KEY_SLASH: return "/";
        case KEY_SEMICOLON: return ";";
        case KEY_APOSTROPHE: return "'";
        case KEY_LEFT_BRACKET: return "[";
        case KEY_RIGHT_BRACKET: return "]";
        case KEY_MINUS: return "-";
        case KEY_EQUAL: return "=";
        case KEY_GRAVE: return "`";
        case KEY_BACKSLASH: return "\\";
        default: break;
    }
    if (code > 32 && code < 127)
    {
        std::snprintf(buffer, sizeof(buffer), "%c", (char)toupper(code));
        return buffer;
    }
    std::snprintf(buffer, sizeof(buffer), "Key %d", code);
    return buffer;
}

const char* PadButtonName(int padButton)
{
    switch (padButton)
    {
        case GAMEPAD_BUTTON_LEFT_FACE_UP: return "D-Pad Up";
        case GAMEPAD_BUTTON_LEFT_FACE_RIGHT: return "D-Pad Right";
        case GAMEPAD_BUTTON_LEFT_FACE_DOWN: return "D-Pad Down";
        case GAMEPAD_BUTTON_LEFT_FACE_LEFT: return "D-Pad Left";
        case GAMEPAD_BUTTON_RIGHT_FACE_UP: return "Y / Triangle";
        case GAMEPAD_BUTTON_RIGHT_FACE_RIGHT: return "B / Circle";
        case GAMEPAD_BUTTON_RIGHT_FACE_DOWN: return "A / Cross";
        case GAMEPAD_BUTTON_RIGHT_FACE_LEFT: return "X / Square";
        case GAMEPAD_BUTTON_LEFT_TRIGGER_1: return "Left Trigger";
        case GAMEPAD_BUTTON_LEFT_TRIGGER_2: return "Left Bumper";
        case GAMEPAD_BUTTON_RIGHT_TRIGGER_1: return "Right Trigger";
        case GAMEPAD_BUTTON_RIGHT_TRIGGER_2: return "Right Bumper";
        case GAMEPAD_BUTTON_MIDDLE_LEFT: return "Back / Select";
        case GAMEPAD_BUTTON_MIDDLE: return "Guide";
        case GAMEPAD_BUTTON_MIDDLE_RIGHT: return "Start";
        case GAMEPAD_BUTTON_LEFT_THUMB: return "Left Stick";
        case GAMEPAD_BUTTON_RIGHT_THUMB: return "Right Stick";
        default: return "Unbound";
    }
}
