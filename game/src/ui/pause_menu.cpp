#include "../systems/game.h"
#include "ui.h"

extern Game* currentGame;

PauseMenuAction DrawPauseMenu(int screenWidth, int screenHeight)
{
    DrawRectangle(0, 0, screenWidth, screenHeight, Color{ 4, 8, 20, 150 });

    // Centered menu panel
    const int panelW = 460;
    const int panelH = 520; // tall enough to enclose the Quit button
    Rectangle panel = {
        screenWidth / 2.0f - panelW / 2.0f,
        190.0f,
        (float)panelW,
        (float)panelH
    };
    DrawPanelBox(panel, Color{ 22, 28, 48, 242 }, Color{ 110, 135, 195, 255 }, 0.06f, 3.0f);

    int pauseX = screenWidth / 2 - MeasureText("PAUSED", 52) / 2;
    DrawTextShadowed("PAUSED", pauseX, 222, 52, RAYWHITE);

    Rectangle resumeBtn = { screenWidth / 2.0f - 160.0f, 300.0f, 320.0f, 58.0f };
    Rectangle menuBtn = { screenWidth / 2.0f - 160.0f, 374.0f, 320.0f, 58.0f };
    Rectangle friendsBtn = { screenWidth / 2.0f - 160.0f, 448.0f, 320.0f, 58.0f };
    Rectangle mpBtn = { screenWidth / 2.0f - 160.0f, 522.0f, 320.0f, 58.0f };
    Rectangle quitBtn = { screenWidth / 2.0f - 160.0f, 596.0f, 320.0f, 58.0f };

    bool multiplayer = currentGame && (currentGame->hostingWorld || currentGame->mpConnected);

    if (DrawUiButton(resumeBtn, "Resume", Color{ 96, 200, 140, 255 }))
        return PauseMenuAction::Resume;

    if (DrawUiButton(menuBtn, "Exit to Menu"))
        return PauseMenuAction::ExitToMenu;

    // Friends toggle button
    if (DrawUiButton(friendsBtn, currentGame->friendsAllowed ? "Friends allowed: ON" : "Friends allowed: OFF",
        currentGame->friendsAllowed ? Styles::ButtonFriendsToggleBg : Styles::ButtonDefaultBg))
    {
        return PauseMenuAction::ToggleFriends;
    }

    if (multiplayer)
    {
        if (DrawUiButton(mpBtn, currentGame->hostingWorld ? "Players & Access" : "Players",
            Color{ 108, 168, 245, 255 }))
        {
            return PauseMenuAction::OpenMpPanel;
        }
    }

    Rectangle quitRect = multiplayer ? Rectangle{ quitBtn.x, quitBtn.y, quitBtn.width, quitBtn.height }
                                     : Rectangle{ mpBtn.x, mpBtn.y, mpBtn.width, mpBtn.height };
    if (DrawUiButton(quitRect, "Quit Game", Color{ 238, 168, 168, 255 }))
        return PauseMenuAction::Quit;

    return PauseMenuAction::None;
}
