#include "raylib.h"
#include "src/systems/game.h"
#include "src/systems/terrain.h"
#include "src/ui/inventory.h"
#include "src/ui/map.h"
#include "src/ui/crafting.h"
#include "src/ui/account_panel.h"
#include "src/ui/styles.h"

#include <cmath>

// The whole interface is laid out on a fixed 1920x1080 canvas. Every frame is
// drawn into a render texture of that size and then scaled (with letterboxing)
// to the real window, and the mouse is mapped onto the same canvas. This keeps
// buttons and the cursor in step on any screen size, aspect ratio, or fullscreen
// resolution, instead of assuming the window is 1920x1080.
static const int DESIGN_WIDTH = 1920;
static const int DESIGN_HEIGHT = 1080;

static bool EscapePressedOnce()
{
    static bool wasDown = false;
    bool isDown = IsKeyDown(KEY_ESCAPE);
    bool pressed = isDown && !wasDown;
    wasDown = isDown;
    return pressed;
}

extern int selectedWorldIndex;
extern char worldNameInput[];
extern char renameInput[];
extern bool friendsToggle;
Game* currentGame = nullptr;

struct Viewport
{
    int realWidth;
    int realHeight;
    float scale;
    float offsetX;
    float offsetY;
};

static Viewport ComputeViewport()
{
    Viewport v;
    v.realWidth = GetScreenWidth();
    v.realHeight = GetScreenHeight();
    if (v.realWidth <= 0) v.realWidth = DESIGN_WIDTH;
    if (v.realHeight <= 0) v.realHeight = DESIGN_HEIGHT;

    float sx = (float)v.realWidth / (float)DESIGN_WIDTH;
    float sy = (float)v.realHeight / (float)DESIGN_HEIGHT;
    v.scale = (sx < sy) ? sx : sy;

    float destW = DESIGN_WIDTH * v.scale;
    float destH = DESIGN_HEIGHT * v.scale;
    v.offsetX = ((float)v.realWidth - destW) / 2.0f;
    v.offsetY = ((float)v.realHeight - destH) / 2.0f;
    return v;
}

static void ApplyMouseTransform(const Viewport& v)
{
    // raylib computes GetMousePosition() as (real + offset) * scale.
    // The result must be: (real - offset) / scale.
    float inverseScale = 1.0f / v.scale;
    SetMouseScale(inverseScale, inverseScale);
    SetMouseOffset((int)(-v.offsetX), (int)(-v.offsetY));
}

static void SaveCurrentWorld(Game& game)
{
    if (game.currentWorldName.empty())
        return;
    if (SaveWorld(game, game.currentWorldName))
    {
        game.saveToastTimer = 2.5f;
    }
}

int main()
{
    const int screenWidth = DESIGN_WIDTH;
    const int screenHeight = DESIGN_HEIGHT;

    std::string windowTitle = std::string("Xenoterra v") + Styles::GameVersion;
    InitWindow(screenWidth, screenHeight, windowTitle.c_str());
    ToggleFullscreen();
    SetTargetFPS(60);
    SetExitKey(KEY_NULL);

    Game game;
    currentGame = &game;
    game.target = LoadRenderTexture(DESIGN_WIDTH, DESIGN_HEIGHT);
    SetTextureFilter(game.target.texture, TEXTURE_FILTER_BILINEAR);
    InitGame(game);
    AccountStartup(game.account);

    while (game.running && !WindowShouldClose())
    {
        if (IsKeyPressed(KEY_F11))
        {
            ToggleFullscreen();
        }

        Viewport viewport = ComputeViewport();
        ApplyMouseTransform(viewport);

        if (game.saveToastTimer > 0.0f)
        {
            game.saveToastTimer -= GetFrameTime();
            if (game.saveToastTimer < 0.0f) game.saveToastTimer = 0.0f;
        }

        AccountAutoSync(game.account, GetFrameTime());

        if (game.state == GameState::Playing)
        {
            if (IsKeyPressed(KEY_M) && !game.craftingOpen)
            {
                game.mapOpen = !game.mapOpen;
            }
            if (IsKeyPressed(KEY_C) && !game.mapOpen && !game.inventory.storageOpen && !game.inventory.isHolding)
            {
                game.craftingOpen = !game.craftingOpen;
            }

            if (EscapePressedOnce())
            {
                if (game.craftingOpen)
                {
                    game.craftingOpen = false;
                }
                else if (game.mapOpen)
                {
                    game.mapOpen = false;
                }
                else
                {
                    game.state = GameState::Paused;
                }
            }
            else
            {
                if (IsKeyPressed(KEY_F5))
                {
                    SaveCurrentWorld(game);
                }
                // While the map or the crafting panel is open the world is on hold.
                if (!game.mapOpen && !game.craftingOpen)
                {
                    UpdateGameplay(game, screenWidth, screenHeight);
                }
            }
        }
        else if (game.state == GameState::Paused)
        {
            if (EscapePressedOnce())
            {
                game.state = GameState::Playing;
            }
        }

        // Determine cursor visibility: inventory active OR game not in Playing state
        bool cursorShouldBeVisible = game.inventory.storageOpen || game.inventory.isHolding || game.mapOpen || game.craftingOpen || game.accountOpen || (game.state != GameState::Playing);

        if (cursorShouldBeVisible && game.cursorHidden)
        {
            EnableCursor();
            game.cursorHidden = false;
        }
        else if (!cursorShouldBeVisible && !game.cursorHidden)
        {
            DisableCursor();
            game.cursorHidden = true;
        }

        BeginTextureMode(game.target);
        ClearBackground(SKYBLUE);

        if (game.state == GameState::MainMenu)
        {
            MainMenuAction action = DrawMainMenu(screenWidth, screenHeight);

            if (game.accountOpen)
            {
                DrawAccountPanel(game, screenWidth, screenHeight);
                if (EscapePressedOnce())
                {
                    game.accountOpen = false;
                }
            }
            else if (action == MainMenuAction::Account)
            {
                game.accountOpen = true;
            }
            else if (action == MainMenuAction::Play)
            {
                game.state = GameState::WorldSelection;
            }
            else if (action == MainMenuAction::Quit)
            {
                game.running = false;
            }
        }
        else if (game.state == GameState::WorldSelection)
        {
            MainMenuAction action = DrawWorldSelection(screenWidth, screenHeight);

            if (action == MainMenuAction::Play)
            {
                // Load selected world
                std::vector<WorldData> worlds = GetWorldList();
                if (selectedWorldIndex >= 0 && selectedWorldIndex < (int)worlds.size())
                {
                    if (LoadWorld(game, worlds[selectedWorldIndex].name))
                    {
                        game.state = GameState::Playing;
                    }
                }
            }
            else if (action == MainMenuAction::CreateWorld)
            {
                std::string worldName(worldNameInput);
                if (worldName.empty())
                {
                    // Don't create world with empty name
                }
                else if (!IsValidWorldName(worldName))
                {
                    ShowMenuError("Invalid name. Use 1-16 characters. Do not use \\ / : * ? \" < > |");
                }
                else if (WorldExists(worldName))
                {
                    ShowMenuError("2 worlds cannot have the same name");
                }
                else
                {
                    GenerateWorld(game);
                    game.currentWorldName = worldName;
                    game.friendsAllowed = friendsToggle;
                    if (SaveWorld(game, worldName))
                    {
                        game.state = GameState::Playing;
                    }
                    else
                    {
                        ShowMenuError("Could not save the new world. Check the Game folder is writable.");
                    }
                }
            }
            else if (action == MainMenuAction::DeleteWorld)
            {
                // Delete selected world
                std::vector<WorldData> worlds = GetWorldList();
                if (selectedWorldIndex >= 0 && selectedWorldIndex < (int)worlds.size())
                {
                    DeleteWorld(worlds[selectedWorldIndex].name);
                    selectedWorldIndex = -1;
                }
            }
            else if (action == MainMenuAction::RenameWorld)
            {
                // Rename selected world
                std::vector<WorldData> worlds = GetWorldList();
                if (selectedWorldIndex >= 0 && selectedWorldIndex < (int)worlds.size())
                {
                    std::string newName(renameInput);
                    if (!newName.empty())
                    {
                        if (!RenameWorld(worlds[selectedWorldIndex].name, newName))
                        {
                            ShowMenuError("Rename failed. That name already exists or is not valid.");
                        }
                        selectedWorldIndex = -1;
                    }
                }
            }
            else if (action == MainMenuAction::Quit)
            {
                game.state = GameState::MainMenu;
            }
        }
        else
        {
            DrawGameScene(game, screenWidth, screenHeight);

            if (game.mapOpen && game.state == GameState::Playing)
            {
                DrawMapOverlay(game, screenWidth, screenHeight);
            }

            if (game.craftingOpen && game.state == GameState::Playing)
            {
                DrawCraftingOverlay(game, screenWidth, screenHeight);
            }

            if (game.state == GameState::Paused)
            {
                PauseMenuAction action = DrawPauseMenu(screenWidth, screenHeight);

                if (action == PauseMenuAction::Resume)
                {
                    game.state = GameState::Playing;
                }
                else if (action == PauseMenuAction::ExitToMenu)
                {
                    // Save world before exiting
                    if (!game.currentWorldName.empty())
                    {
                        SaveWorld(game, game.currentWorldName);
                    }
                    ResetWorld(game);
                    game.state = GameState::MainMenu;
                    selectedWorldIndex = -1;
                }
                else if (action == PauseMenuAction::ToggleFriends)
                {
                    game.friendsAllowed = !game.friendsAllowed;
                }
                else if (action == PauseMenuAction::Quit)
                {
                    // Save before quitting so progress is not lost.
                    SaveCurrentWorld(game);
                    game.running = false;
                }
            }
        }

        if (game.saveToastTimer > 0.0f)
        {
            const char* toast = "World saved";
            int toastWidth = MeasureText(toast, 24);
            DrawRectangle(screenWidth / 2 - toastWidth / 2 - 16, 24, toastWidth + 32, 44, Color{ 20, 26, 44, 220 });
            DrawRectangleLines(screenWidth / 2 - toastWidth / 2 - 16, 24, toastWidth + 32, 44, Color{ 120, 150, 210, 255 });
            DrawText(toast, screenWidth / 2 - toastWidth / 2, 34, 24, RAYWHITE);
        }

        EndTextureMode();

        BeginDrawing();
        ClearBackground(BLACK);
        Rectangle source = { 0.0f, 0.0f, (float)game.target.texture.width, -(float)game.target.texture.height };
        Rectangle dest = {
            viewport.offsetX,
            viewport.offsetY,
            DESIGN_WIDTH * viewport.scale,
            DESIGN_HEIGHT * viewport.scale
        };
        DrawTexturePro(game.target.texture, source, dest, Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
        EndDrawing();
    }

    // Closing the window (or any quit path) while in a world must save it.
    if (!game.currentWorldName.empty() &&
        (game.state == GameState::Playing || game.state == GameState::Paused))
    {
        SaveWorld(game, game.currentWorldName);
    }

    AccountShutdown(game.account);
    Terrain::Unload();
    UnloadRenderTexture(game.target);
    CloseWindow();
    return 0;
}
