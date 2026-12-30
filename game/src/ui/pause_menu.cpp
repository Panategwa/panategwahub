#include "../systems/game.h"
#include "ui.h"

extern Game* currentGame;

PauseMenuAction DrawPauseMenu(int screenWidth, int screenHeight)
{
    DrawRectangle(0, 0, screenWidth, screenHeight, Color{ 4, 8, 20, 160 });

    // Centered menu panel with roomy buttons so it reads from further away.
    const int panelW = 560;
    const int panelH = 800;
    Rectangle panel = {
        screenWidth / 2.0f - panelW / 2.0f,
        130.0f,
        (float)panelW,
        (float)panelH
    };
    DrawPanelBox(panel, Color{ 22, 28, 48, 244 }, Color{ 110, 135, 195, 255 }, 0.06f, 3.0f);

    int pauseX = screenWidth / 2 - MeasureText("PAUSED", 60) / 2;
    DrawTextShadowed("PAUSED", pauseX, 162, 60, RAYWHITE);

    bool multiplayer = currentGame && (currentGame->hostingWorld || currentGame->mpConnected || currentGame->remotePlayers.size() > 0);

    float btnX = screenWidth / 2.0f - 190.0f;
    float btnY = 264.0f;
    const float btnW = 380.0f;
    const float btnH = 68.0f;
    const float step = 82.0f;

    if (DrawUiButton(Rectangle{ btnX, btnY, btnW, btnH }, "Resume", Color{ 96, 200, 140, 255 }))
        return PauseMenuAction::Resume;
    btnY += step;

    if (DrawUiButton(Rectangle{ btnX, btnY, btnW, btnH }, "Settings", Color{ 214, 224, 240, 255 }))
        return PauseMenuAction::OpenSettings;
    btnY += step;

    if (multiplayer)
    {
        if (DrawUiButton(Rectangle{ btnX, btnY, btnW, btnH }, currentGame->hostingWorld ? "Players & Access" : "Players",
            Color{ 108, 168, 245, 255 }))
        {
            return PauseMenuAction::OpenMpPanel;
        }
        btnY += step;
    }

    if (DrawUiButton(Rectangle{ btnX, btnY, btnW, btnH }, currentGame->friendsAllowed ? "Friends allowed: ON" : "Friends allowed: OFF",
        currentGame->friendsAllowed ? Styles::ButtonFriendsToggleBg : Styles::ButtonDefaultBg))
    {
        return PauseMenuAction::ToggleFriends;
    }
    btnY += step;

    if (DrawUiButton(Rectangle{ btnX, btnY, btnW, btnH }, "Exit to Menu"))
        return PauseMenuAction::ExitToMenu;
    btnY += step;

    if (DrawUiButton(Rectangle{ btnX, btnY, btnW, btnH }, "Quit Game", Color{ 238, 168, 168, 255 }))
        return PauseMenuAction::Quit;

    return PauseMenuAction::None;
}

// Death screen: the world behind it is fully black. The player can respawn on
// the ship base or go back to the main menu.
DeathMenuAction DrawDeathScreen(int screenWidth, int screenHeight)
{
    (void)screenHeight;
    const char* title = "YOU DIED";
    int titleW = MeasureText(title, 104);
    DrawText(title, screenWidth / 2 - titleW / 2 + 3, 263, 104, Color{ 70, 0, 0, 255 });
    DrawText(title, screenWidth / 2 - titleW / 2, 260, 104, Color{ 225, 55, 55, 255 });

    const char* sub = "Your progress is saved.";
    int subW = MeasureText(sub, 32);
    DrawText(sub, screenWidth / 2 - subW / 2, 430, 32, Color{ 190, 200, 220, 255 });

    const char* hint = "A friend can revive you with a Medkit within 10 seconds of your death.";
    int hintW = MeasureText(hint, 24);
    DrawText(hint, screenWidth / 2 - hintW / 2, 486, 24, Color{ 140, 152, 178, 255 });

    const float btnW = 460.0f;
    const float btnH = 80.0f;
    const float btnX = screenWidth / 2.0f - btnW / 2.0f;

    if (DrawUiButton(Rectangle{ btnX, 580.0f, btnW, btnH }, "Respawn at Ship", Color{ 96, 200, 140, 255 }))
        return DeathMenuAction::Respawn;
    if (DrawUiButton(Rectangle{ btnX, 686.0f, btnW, btnH }, "Main Menu", Color{ 214, 224, 240, 255 }))
        return DeathMenuAction::MainMenu;

    return DeathMenuAction::None;
}
