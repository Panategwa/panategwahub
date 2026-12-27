#include "../systems/game.h"
#include "ui.h"

extern Game* currentGame;

PauseMenuAction DrawPauseMenu(int screenWidth, int screenHeight)
{
    DrawRectangle(0, 0, screenWidth, screenHeight, Color{ 4, 8, 20, 150 });

    // Centered menu panel
    const int panelW = 460;
    const int panelH = 670;
    Rectangle panel = {
        screenWidth / 2.0f - panelW / 2.0f,
        140.0f,
        (float)panelW,
        (float)panelH
    };
    DrawPanelBox(panel, Color{ 22, 28, 48, 242 }, Color{ 110, 135, 195, 255 }, 0.06f, 3.0f);

    int pauseX = screenWidth / 2 - MeasureText("PAUSED", 52) / 2;
    DrawTextShadowed("PAUSED", pauseX, 168, 52, RAYWHITE);

    bool multiplayer = currentGame && (currentGame->hostingWorld || currentGame->mpConnected || currentGame->remotePlayers.size() > 0);

    float btnX = screenWidth / 2.0f - 160.0f;
    float btnY = 244.0f;
    const float btnH = 56.0f;
    const float step = 66.0f;

    if (DrawUiButton(Rectangle{ btnX, btnY, 320.0f, btnH }, "Resume", Color{ 96, 200, 140, 255 }))
        return PauseMenuAction::Resume;
    btnY += step;

    if (DrawUiButton(Rectangle{ btnX, btnY, 320.0f, btnH }, "Settings", Color{ 214, 224, 240, 255 }))
        return PauseMenuAction::OpenSettings;
    btnY += step;

    if (multiplayer)
    {
        if (DrawUiButton(Rectangle{ btnX, btnY, 320.0f, btnH }, currentGame->hostingWorld ? "Players & Access" : "Players",
            Color{ 108, 168, 245, 255 }))
        {
            return PauseMenuAction::OpenMpPanel;
        }
        btnY += step;
    }

    if (DrawUiButton(Rectangle{ btnX, btnY, 320.0f, btnH }, currentGame->friendsAllowed ? "Friends allowed: ON" : "Friends allowed: OFF",
        currentGame->friendsAllowed ? Styles::ButtonFriendsToggleBg : Styles::ButtonDefaultBg))
    {
        return PauseMenuAction::ToggleFriends;
    }
    btnY += step;

    if (DrawUiButton(Rectangle{ btnX, btnY, 320.0f, btnH }, "Exit to Menu"))
        return PauseMenuAction::ExitToMenu;
    btnY += step;

    if (DrawUiButton(Rectangle{ btnX, btnY, 320.0f, btnH }, "Quit Game", Color{ 238, 168, 168, 255 }))
        return PauseMenuAction::Quit;

    return PauseMenuAction::None;
}
