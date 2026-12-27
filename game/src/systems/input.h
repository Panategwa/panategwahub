#pragma once
#include "raylib.h"
#include "settings.h"

// Unified input: keyboard, mouse, controller, and a virtual pointer that lets
// a controller click every menu button.
//
// Call InputUpdate once per frame before any movement or UI code.
void InputUpdate(float dt, bool cursorVisible);

// True when the action's keyboard key/mouse button or controller button is held / just pressed.
bool ActionDown(GameAction action);
bool ActionPressed(GameAction action);

bool PadConnected();
bool PadPausePressed(); // controller Start button
bool PadLook(float& lookX, float& lookY);
float PadMoveX();
float PadMoveY();

// Pointer used by all menus and overlays. Follows the mouse, or the virtual
// cursor driven by the controller when the controller was used last.
Vector2 PointerPos();
bool PointerDown();
bool PointerPressed();
bool PointerReleased();

// Reads the next key, mouse button or controller button for rebinding.
// Returns 0 = nothing, 1 = key/mouse captured (code = keyboard key or 1000+n),
// 2 = controller button captured (code = button index), 3 = cancelled (Esc).
int CaptureControl(int& code);

// Human readable names for bindings.
const char* InputCodeName(int code);
const char* PadButtonName(int padButton);
