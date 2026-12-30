#include "../systems/game.h"
#include "ui.h"
#include "styles.h"
#include <string>
#include <cstring>

int selectedWorldIndex = -1;
static int optionsWorldIndex = -1;
char worldNameInput[17] = ""; // 16 chars + null terminator
char renameInput[17] = ""; // For renaming worlds
static bool isTyping = false;
static bool isRenaming = false;
static int cursorBlinkTimer = 0;
static bool showCursor = true;
bool friendsToggle = false;
static int keyRepeatTimer = 0;
static int lastKeyPressed = 0;
float errorTimer = 0.0f;
bool showError = false;
static char errorMessage[160] = "";
static int renamingWorldIndex = -1;
static bool renameInputActive = false;
// Index of the world whose Delete button is waiting for a second click.
static int deleteConfirmIndex = -1;
// World waiting for the player to confirm loading an old-version world.
static int versionWarningWorldIndex = -1;

void ShowMenuError(const char* message)
{
    strncpy(errorMessage, message ? message : "", sizeof(errorMessage) - 1);
    errorMessage[sizeof(errorMessage) - 1] = '\0';
    showError = true;
    errorTimer = 5.0f;
}

// Draws and ticks the error toast. Called once per frame by the active menu.
static void DrawMenuErrorToast(int screenWidth)
{
    if (!showError) return;

    errorTimer -= GetFrameTime();
    if (errorTimer <= 0.0f)
    {
        showError = false;
        errorMessage[0] = '\0';
        return;
    }

    const char* text = errorMessage[0] ? errorMessage : "Something went wrong";
    int textWidth = MeasureText(text, Styles::ErrorToastFont);
    DrawRectangle(screenWidth / 2 - textWidth / 2 - 20, 50, textWidth + 40, 50, Styles::ErrorToastBg);
    DrawText(text, screenWidth / 2 - textWidth / 2, 65, Styles::ErrorToastFont, Styles::ErrorToastText);
}

MainMenuAction DrawMainMenu(int screenWidth, int screenHeight)
{
    // Backdrop: gradient sky, stars and a decorative planet
    DrawVGradient(Styles::MenuBgTop, Styles::MenuBgBottom, screenWidth, screenHeight);
    unsigned int starSeed = 1337u;
    for (int i = 0; i < 90; i++)
    {
        starSeed = starSeed * 1664525u + 1013904223u;
        int sx = (int)(starSeed % (unsigned int)screenWidth);
        starSeed = starSeed * 1664525u + 1013904223u;
        int sy = (int)(starSeed % 640u);
        DrawCircle(sx, sy, (i % 5 == 0) ? 2.0f : 1.0f, Color{ 220, 230, 255, (unsigned char)(90 + (i * 17) % 130) });
    }

    int planetR = 165;
    int planetX = screenWidth / 2;
    int planetY = 360;
    DrawCircle(planetX, planetY, planetR + 34, Color{ 90, 120, 180, 55 });
    DrawCircle(planetX, planetY, planetR, Color{ 28, 42, 84, 255 });
    DrawCircle(planetX - 52, planetY - 52, planetR - 42, Color{ 62, 92, 156, 255 });
    DrawCircle(planetX + 34, planetY + 46, 22, Color{ 46, 72, 128, 200 });

    int titleX = screenWidth / 2 - MeasureText("XENOTERRA", 64) / 2;
    DrawTextShadowed("XENOTERRA", titleX + 3, Styles::MainMenuTitleY + 4, 64, Color{ 0, 0, 0, 110 }, BLACK, 0);
    DrawTextShadowed("XENOTERRA", titleX, Styles::MainMenuTitleY, 64, RAYWHITE);

    std::string subtitle = std::string("Stranded on an alien planet  -  Version ") + Styles::game_version;
    DrawText(subtitle.c_str(),
        screenWidth / 2 - MeasureText(subtitle.c_str(), Styles::MainMenuSubtitleSize) / 2,
        Styles::MainMenuSubtitleY + 12, Styles::MainMenuSubtitleSize, Color{ 184, 200, 234, 255 });

    DrawMenuErrorToast(screenWidth);

    Rectangle playBtn = {
        screenWidth / 2.0f - Styles::MainMenuBtnWidth / 2.0f,
        (float)Styles::MainMenuPlayY,
        (float)Styles::MainMenuBtnWidth,
        (float)Styles::MainMenuBtnHeight
    };
    Rectangle accountBtn = {
        screenWidth / 2.0f - Styles::MainMenuBtnWidth / 2.0f,
        (float)Styles::MainMenuAccountY,
        (float)Styles::MainMenuBtnWidth,
        (float)Styles::MainMenuBtnHeight
    };
    Rectangle multiplayerBtn = {
        screenWidth / 2.0f - Styles::MainMenuBtnWidth / 2.0f,
        (float)Styles::MainMenuMultiplayerY,
        (float)Styles::MainMenuBtnWidth,
        (float)Styles::MainMenuBtnHeight
    };
    Rectangle settingsBtn = {
        screenWidth / 2.0f - Styles::MainMenuBtnWidth / 2.0f,
        (float)Styles::MainMenuSettingsY,
        (float)Styles::MainMenuBtnWidth,
        (float)Styles::MainMenuBtnHeight
    };
    Rectangle quitBtn = {
        screenWidth / 2.0f - Styles::MainMenuBtnWidth / 2.0f,
        (float)Styles::MainMenuQuitY,
        (float)Styles::MainMenuBtnWidth,
        (float)Styles::MainMenuBtnHeight
    };

    if (DrawUiButton(playBtn, "Play", Color{ 96, 200, 140, 255 })) return MainMenuAction::Play;
    if (DrawUiButton(multiplayerBtn, "Multiplayer", Color{ 108, 168, 245, 255 })) return MainMenuAction::Multiplayer;
    if (DrawUiButton(accountBtn, "Account", Color{ 214, 224, 240, 255 })) return MainMenuAction::Account;
    if (DrawUiButton(settingsBtn, "Settings", Color{ 214, 224, 240, 255 })) return MainMenuAction::Settings;
    if (DrawUiButton(quitBtn, "Quit", Color{ 238, 168, 168, 255 })) return MainMenuAction::Quit;

    DrawText("WASD = move   SPACE = jump   C = craft   M = map   B = build preview   ESC = pause",
        screenWidth / 2 - MeasureText("WASD = move   SPACE = jump   C = craft   M = map   B = build preview   ESC = pause", 20) / 2,
        Styles::MainMenuHelpTextY, 20, Styles::HintTextColor);

    std::string ver = Styles::game_version;
    DrawText(ver.c_str(),
        screenWidth - MeasureText(ver.c_str(), 20) - 24,
        screenHeight - 44, 20, Styles::HintTextColor);

    return MainMenuAction::None;
}

MainMenuAction DrawWorldSelection(int screenWidth, int screenHeight)
{
    DrawVGradient(Styles::MenuBgTop, Styles::MenuBgBottom, screenWidth, screenHeight);

    int selTitleX = screenWidth / 2 - MeasureText("Select World", Styles::MainMenuTitleSize) / 2;
    DrawTextShadowed("Select World", selTitleX, Styles::MainMenuTitleY, Styles::MainMenuTitleSize, Styles::TitleColor);

    DrawMenuErrorToast(screenWidth);

    std::vector<WorldData> worlds = GetWorldList();

    // Old-world warning: the world can still be loaded, but the player sees
    // which version made it first. Cancel goes back to the world list.
    if (versionWarningWorldIndex >= 0 && versionWarningWorldIndex < (int)worlds.size())
    {
        DrawRectangle(0, 0, screenWidth, screenHeight, Color{ 0, 0, 0, 150 });
        int w = 760;
        int h = 320;
        int x = screenWidth / 2 - w / 2;
        int y = screenHeight / 2 - h / 2;
        DrawPanelBox(Rectangle{ (float)x, (float)y, (float)w, (float)h }, Styles::PanelBg, Styles::PanelBorder);
        DrawText("Old world version", x + 32, y + 28, 34, Color{ 255, 210, 120, 255 });
        std::string line1 = "\"" + worlds[versionWarningWorldIndex].name + "\" was saved with " + WorldVersionLabel(worlds[versionWarningWorldIndex].gameVersion) + ".";
        std::string line2 = std::string("You are running ") + Styles::game_version + ".";
        DrawText(line1.c_str(), x + 32, y + 86, 22, RAYWHITE);
        DrawText(line2.c_str(), x + 32, y + 120, 22, RAYWHITE);
        DrawText("You can still join this world, but some things may not work correctly.", x + 32, y + 166, 20, Color{ 190, 205, 230, 255 });
        Rectangle playBtn = { (float)(x + 32), (float)(y + h - 84), 320.0f, 48.0f };
        Rectangle cancelBtn = { (float)(x + w - 32 - 240), (float)(y + h - 84), 240.0f, 48.0f };
        if (DrawUiButton(playBtn, "Join anyway", Color{ 240, 200, 120, 255 }))
        {
            selectedWorldIndex = versionWarningWorldIndex;
            versionWarningWorldIndex = -1;
            return MainMenuAction::Play;
        }
        if (DrawUiButton(cancelBtn, "Cancel"))
        {
            versionWarningWorldIndex = -1;
            selectedWorldIndex = -1;
        }
        return MainMenuAction::None;
    }

    // ---- Left side: Create New World panel ----
    int leftX = Styles::SelectionLeftX;
    int createPanelX = leftX;
    int createPanelY = Styles::PanelStartY;

    DrawPanelBox(Rectangle{ (float)createPanelX, (float)createPanelY, (float)Styles::PanelWidth, (float)Styles::PanelHeight },
        Styles::PanelBg, Styles::PanelBorder);

    DrawText("Create New World",
        createPanelX + Styles::PanelTitleYOffset, createPanelY + Styles::PanelTitleYOffset,
        Styles::PanelTitleSize, Styles::SubtitleColor);

    Rectangle nameInputBox = {
        (float)(createPanelX + Styles::CreateInputLeftPad),
        (float)Styles::CreateNameInputY,
        (float)Styles::CreateInputWidth,
        (float)Styles::CreateInputHeight
    };
    DrawRectangleRec(nameInputBox, isTyping ? Styles::TextInputActiveBg : Styles::TextInputNormalBg);
    int textY = (int)nameInputBox.y + 14;
    DrawText(worldNameInput,
        (int)nameInputBox.x + Styles::CreateInputPadding,
        textY, 20, Styles::TextInputText);

    if (isTyping)
    {
        cursorBlinkTimer++;
        if (cursorBlinkTimer > 30) { showCursor = !showCursor; cursorBlinkTimer = 0; }
        if (showCursor)
        {
            int tw = MeasureText(worldNameInput, 20);
            DrawText("|",
                (int)nameInputBox.x + Styles::CreateInputPadding + tw,
                textY, 20, Styles::InputCursorColor);
        }
    }

    if (isTyping)
    {
        int ch = GetCharPressed();
        int key = GetKeyPressed();

        if (ch != 0)
        {
            int len = (int)strlen(worldNameInput);
            if (len < 16)
            {
                worldNameInput[len] = (char)ch;
                worldNameInput[len + 1] = '\0';
            }
        }
        else if (key != 0)
        {
            lastKeyPressed = key;
            keyRepeatTimer = 0;
            int len = (int)strlen(worldNameInput);
            if (key == KEY_BACKSPACE && len > 0) worldNameInput[len - 1] = '\0';
        }
        else if (IsKeyDown(lastKeyPressed))
        {
            keyRepeatTimer++;
            if (keyRepeatTimer > 30 && keyRepeatTimer % 5 == 0 && lastKeyPressed == KEY_BACKSPACE)
            {
                int len = (int)strlen(worldNameInput);
                if (len > 0) worldNameInput[len - 1] = '\0';
            }
        }
        else keyRepeatTimer = 0;
    }

    int charCount = (int)strlen(worldNameInput);
    char countText[32];
    sprintf(countText, "%d/16", charCount);
    DrawText(countText,
        (int)nameInputBox.x + Styles::CreateInputLeftPad,
        (int)nameInputBox.y + Styles::CreateInputHeight + Styles::CharCountExtraBottomPad, 16, Styles::HintTextColor);

    if (PointerPressed())
    {
        Vector2 mp = PointerPos();
        isTyping = CheckCollisionPointRec(mp, nameInputBox);
    }

    Rectangle friendsToggleBox = {
        (float)(createPanelX + 20),
        (float)Styles::CreateFriendsY,
        (float)Styles::CreateBtnWidth,
        (float)Styles::CreateBtnHeight
    };
    if (DrawUiButton(friendsToggleBox, "Allow friends",
        friendsToggle ? Styles::ButtonFriendsToggleBg : Styles::ButtonDefaultBg))
    {
        friendsToggle = !friendsToggle;
    }

    Rectangle createBtn = {
        (float)(createPanelX + 20),
        (float)Styles::CreateBtnY,
        (float)Styles::CreateBtnWidth,
        (float)Styles::CreateBtnHeight
    };
    if (DrawUiButton(createBtn, "Create")) return MainMenuAction::CreateWorld;

    // ---- Right side: Load World panel ----
    int rightX = Styles::SelectionRightX;

    DrawPanelBox(Rectangle{ (float)rightX, (float)Styles::PanelStartY, (float)Styles::PanelWidth, (float)Styles::PanelHeight },
        Styles::PanelBg, Styles::PanelBorder);

    DrawText("Load World",
        rightX + Styles::WorldListLeftPad, Styles::WorldListTitleY,
        Styles::PanelTitleSize, Styles::SubtitleColor);

    int startY = Styles::WorldListStartY;
    int listLeftX = rightX + Styles::WorldListLeftPad;
    int optionsMenuY = startY;
    Rectangle lastClickedOptionsBtn = { 0, 0, 0, 0 };

    for (size_t i = 0; i < worlds.size(); i++)
    {
        bool isEditing = (renamingWorldIndex == (int)i);

        Rectangle worldBtn = {
            (float)(listLeftX),
            (float)(startY + i * (Styles::WorldRowHeight + Styles::WorldListSpacing)),
            (float)Styles::WorldNameBtnWidth,
            (float)Styles::WorldBtnHeight
        };
        Rectangle optBtn = {
            (float)(listLeftX + Styles::WorldNameBtnWidth + 4),
            (float)(startY + i * (Styles::WorldRowHeight + Styles::WorldListSpacing)),
            (float)Styles::WorldOptBtnWidth,
            (float)Styles::WorldBtnHeight
        };

        if ((int)i == selectedWorldIndex && !isEditing)
            DrawRectangleRec(worldBtn, LIGHTGRAY);

        if (isEditing)
        {
            float ry = worldBtn.y;
            float rx = worldBtn.x;
            float rw = Styles::WorldNameBtnWidth + Styles::WorldOptBtnWidth + 4;

            Rectangle renameBox = { (float)listLeftX, ry, rw, (float)Styles::WorldBtnHeight - 2 };
            DrawRectangleRec(renameBox, Color{ 245, 250, 255, 255 });
            DrawRectangleLinesEx(renameBox, 2, BLUE);
            DrawText(renameInput, (int)rx + Styles::RenameBoxPadX, (int)ry + Styles::RenameBoxPadY, Styles::RenameFontSize, Styles::TextInputText);

            if (renameInputActive)
            {
                renamingWorldIndex = (int)i;
                cursorBlinkTimer++;
                if (cursorBlinkTimer > 30) { showCursor = !showCursor; cursorBlinkTimer = 0; }
                if (showCursor)
                {
                    int tw = MeasureText(renameInput, Styles::RenameFontSize);
                    DrawText("|", (int)rx + Styles::RenameBoxPadX + tw, (int)ry + Styles::RenameBoxPadY, Styles::RenameFontSize, Styles::InputCursorColor);
                }

                int rlen = (int)strlen(renameInput);
                char rcount[32];
                sprintf(rcount, "%d/16", rlen);
                DrawText(rcount,
                    (int)rx + Styles::RenameBoxPadX,
                    (int)(ry + Styles::WorldBtnHeight - 2 + 4),
                    14, Styles::HintTextColor);
            }

            if (renameInputActive)
            {
                int ch = GetCharPressed();
                int key = GetKeyPressed();

                if (ch != 0)
                {
                    int len = (int)strlen(renameInput);
                    if (len < 16)
                    {
                        renameInput[len] = (char)ch;
                        renameInput[len + 1] = '\0';
                    }
                }
                else if (key != 0)
                {
                    lastKeyPressed = key;
                    keyRepeatTimer = 0;
                    int len = (int)strlen(renameInput);
                    if (key == KEY_BACKSPACE && len > 0) renameInput[len - 1] = '\0';
                    else if (key == KEY_ENTER)
                    {
                        std::string newName(renameInput);
                        if (!newName.empty() && newName != worlds[i].name)
                        {
                            if (RenameWorld(worlds[i].name, newName)) worlds = GetWorldList();
                            else ShowMenuError("Rename failed. That name already exists or is not valid.");
                        }
                        renamingWorldIndex = -1;
                        renameInputActive = false;
                        renameInput[0] = '\0';
                    }
                    else if (key == KEY_ESCAPE)
                    {
                        renamingWorldIndex = -1;
                        renameInputActive = false;
                        renameInput[0] = '\0';
                    }
                }
                else if (IsKeyDown(lastKeyPressed))
                {
                    keyRepeatTimer++;
                    if (keyRepeatTimer > 30 && keyRepeatTimer % 5 == 0)
                    {
                        int len = (int)strlen(renameInput);
                        if (lastKeyPressed == KEY_BACKSPACE && len > 0) renameInput[len - 1] = '\0';
                        else if (lastKeyPressed == KEY_ESCAPE)
                        {
                            renamingWorldIndex = -1;
                            renameInputActive = false;
                            renameInput[0] = '\0';
                        }
                    }
                }
                else keyRepeatTimer = 0;
            }

            if (!renameInputActive && PointerPressed())
            {
                Vector2 mp = PointerPos();
                if (CheckCollisionPointRec(mp, worldBtn))
                {
                    renameInputActive = true;
                    strncpy(renameInput, worlds[i].name.c_str(), 16);
                    renameInput[16] = '\0';
                    lastKeyPressed = 0;
                }
            }

            if (renameInputActive && PointerPressed())
            {
                Vector2 mp = PointerPos();
                if (!CheckCollisionPointRec(mp, renameBox))
                {
                    if (renamingWorldIndex >= 0 && renamingWorldIndex < (int)worlds.size())
                    {
                        std::string newName(renameInput);
                        if (!newName.empty() && newName != worlds[renamingWorldIndex].name)
                        {
                            if (RenameWorld(worlds[renamingWorldIndex].name, newName)) worlds = GetWorldList();
                            else ShowMenuError("Rename failed. That name already exists or is not valid.");
                        }
                    }
                    renamingWorldIndex = -1;
                    renameInputActive = false;
                    renameInput[0] = '\0';
                }
            }
        }
        else
        {
            if (DrawUiButton(worldBtn, worlds[i].name.c_str()))
            {
                selectedWorldIndex = (int)i;
                if (IsOldWorldVersion(worlds[i].gameVersion))
                {
                    versionWarningWorldIndex = (int)i;
                    return MainMenuAction::None;
                }
                return MainMenuAction::Play;
            }
        }

        if (!isEditing && DrawUiButton(optBtn, "..."))
        {
            optionsWorldIndex = (int)i;
            deleteConfirmIndex = -1;
            lastClickedOptionsBtn = optBtn;
            optionsMenuY = (int)worldBtn.y;
        }
    }

    // ---- Options panel ----
    if (optionsWorldIndex >= 0 && optionsWorldIndex < (int)worlds.size())
    {
        int optX = Styles::OptionsOffsetX;
        int optY = optionsMenuY;
        int optW = Styles::OptionsWidth;
        int optH = Styles::OptionsHeight;

        Rectangle optionsPanel = { (float)optX, (float)optY, (float)optW, (float)optH };
        DrawPanelBox(optionsPanel, Styles::PanelBg, Styles::PanelBorder);
        DrawText("Options",
            optX + Styles::OptionsSidePad, optY + Styles::OptionsTitleOffset,
            Styles::OptionsTitleSize, Styles::TitleColor);

        int btnY = optY + Styles::OptionsTopGap;
        int btnW = optW - Styles::OptionsSidePad * 2;

        Rectangle friendsBtn = { (float)(optX + Styles::OptionsSidePad), (float)btnY, (float)btnW, (float)Styles::OptionsBtnHeight };
        if (DrawUiButton(friendsBtn, "Allow friends",
            worlds[optionsWorldIndex].friendsAllowed ? Styles::ButtonFriendsToggleBg : Styles::ButtonDefaultBg))
        {
            worlds[optionsWorldIndex].friendsAllowed = !worlds[optionsWorldIndex].friendsAllowed;
            Game tempGame;
            InitGame(tempGame);
            if (LoadWorld(tempGame, worlds[optionsWorldIndex].name))
            {
                tempGame.friendsAllowed = worlds[optionsWorldIndex].friendsAllowed;
                SaveWorld(tempGame, worlds[optionsWorldIndex].name);
            }
        }

        btnY += Styles::OptionsBtnHeight + Styles::OptionsBtnGap;

        float halfW = (btnW - Styles::OptionsBtnGap) / 2.0f;

        Rectangle renameBtn = { (float)(optX + 12), (float)btnY, halfW, (float)Styles::OptionsBtnHeight };
        if (DrawUiButton(renameBtn, "Rename"))
        {
            renamingWorldIndex = optionsWorldIndex;
            renameInputActive = true;
            strncpy(renameInput, worlds[optionsWorldIndex].name.c_str(), 16);
            renameInput[16] = '\0';
            lastKeyPressed = 0;
            optionsWorldIndex = -1;
        }

        Rectangle deleteBtn = { (float)(optX + 12 + halfW + Styles::OptionsBtnGap), (float)btnY, halfW, (float)Styles::OptionsBtnHeight };
        bool confirmingDelete = (deleteConfirmIndex == optionsWorldIndex);
        if (DrawUiButton(deleteBtn, confirmingDelete ? "Confirm" : "Delete",
            confirmingDelete ? Color{ 240, 170, 170, 255 } : Styles::ButtonDefaultBg))
        {
            if (confirmingDelete)
            {
                selectedWorldIndex = optionsWorldIndex;
                optionsWorldIndex = -1;
                deleteConfirmIndex = -1;
                return MainMenuAction::DeleteWorld;
            }
            // First click only arms the button, so a world is never deleted by one click.
            deleteConfirmIndex = optionsWorldIndex;
        }

        if (PointerPressed())
        {
            Vector2 mp = PointerPos();
            if (!CheckCollisionPointRec(mp, optionsPanel) &&
                !CheckCollisionPointRec(mp, friendsBtn) &&
                !CheckCollisionPointRec(mp, renameBtn) &&
                !CheckCollisionPointRec(mp, deleteBtn) &&
                !CheckCollisionPointRec(mp, lastClickedOptionsBtn))
            {
                optionsWorldIndex = -1;
                deleteConfirmIndex = -1;
                renamingWorldIndex = -1;
                renameInputActive = false;
                renameInput[0] = '\0';
            }
        }
    }

    Rectangle backBtn = {
        (float)(leftX),
        (float)Styles::BackBtnY,
        (float)Styles::BackBtnWidth,
        (float)Styles::BackBtnHeight
    };
    if (DrawUiButton(backBtn, "Back")) return MainMenuAction::Quit;

    return MainMenuAction::None;
}
