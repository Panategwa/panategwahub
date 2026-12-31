#include "raylib.h"
#include "rlgl.h"
#include "src/systems/game.h"
#include "src/systems/terrain.h"
#include "src/systems/sky.h"
#include "src/systems/sunlight.h"
#include "src/systems/godrays.h"
#include "src/systems/multiplayer.h"
#include "src/systems/account.h"
#include "src/systems/settings.h"
#include "src/systems/input.h"
#include "src/systems/audio.h"
#include "src/ui/multiplayer_ui.h"
#include "src/ui/inventory.h"
#include "src/ui/map.h"
#include "src/ui/crafting.h"
#include "src/ui/account_panel.h"
#include "src/ui/settings_ui.h"
#include "src/ui/styles.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <string>

// The whole interface is laid out on a fixed 1920x1080 canvas. Every frame is
// drawn into a render texture of that size and then scaled (with letterboxing)
// to the real window, and the mouse is mapped onto the same canvas. This keeps
// buttons and the cursor in step on any screen size, aspect ratio, or fullscreen
// resolution, instead of assuming the window is 1920x1080.
static const int DESIGN_WIDTH = 1920;
static const int DESIGN_HEIGHT = 1080;

// F12 saves a screenshot into a Screenshots folder next to the game.
static std::string NewScreenshotPath()
{
    std::error_code ec;
    std::filesystem::path dir = std::filesystem::path(GetApplicationDirectory()) / "Screenshots";
    std::filesystem::create_directories(dir, ec);
    std::time_t now = std::time(nullptr);
    std::tm tm = {};
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    tm = *std::localtime(&now);
#endif
    char name[64];
    std::strftime(name, sizeof(name), "xenoterra-%Y%m%d-%H%M%S.png", &tm);
    return (dir / name).string();
}

static bool SaveGameScreenshot(const std::string& path)
{
    // Push the waiting 2D batch to the screen first, so the picture is whole.
    rlDrawRenderBatchActive();
    Image image = LoadImageFromScreen();
    if (image.data == nullptr)
        return false;
    bool ok = ExportImage(image, path.c_str());
    UnloadImage(image);
    return ok;
}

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

// Full-screen blur used when health is low. The blur radius grows with the
// heartbeat pulse, so the picture breathes with the sound.
static Shader g_blurShader = { 0 };
static int g_blurTexelLoc = -1;
static int g_blurAmountLoc = -1;
static bool g_blurReady = false;

static void InitBlurShader()
{
    const char* vs =
        "#version 330\n"
        "in vec3 vertexPosition;\n"
        "in vec2 vertexTexCoord;\n"
        "in vec4 vertexColor;\n"
        "uniform mat4 mvp;\n"
        "out vec2 fragTexCoord;\n"
        "out vec4 fragColor;\n"
        "void main()\n"
        "{\n"
        "    fragTexCoord = vertexTexCoord;\n"
        "    fragColor = vertexColor;\n"
        "    gl_Position = mvp*vec4(vertexPosition, 1.0);\n"
        "}\n";
    const char* fs =
        "#version 330\n"
        "in vec2 fragTexCoord;\n"
        "in vec4 fragColor;\n"
        "out vec4 finalColor;\n"
        "uniform sampler2D texture0;\n"
        "uniform vec4 colDiffuse;\n"
        "uniform vec2 texelSize;\n"
        "uniform float blurAmount;\n"
        "void main()\n"
        "{\n"
        "    vec4 color = texture(texture0, fragTexCoord);\n"
        "    if (blurAmount > 0.001)\n"
        "    {\n"
        "        vec2 o = texelSize * blurAmount;\n"
        "        vec4 sum = color * 0.40;\n"
        "        sum += (texture(texture0, fragTexCoord + vec2(o.x, 0.0)) + texture(texture0, fragTexCoord - vec2(o.x, 0.0)) + texture(texture0, fragTexCoord + vec2(0.0, o.y)) + texture(texture0, fragTexCoord - vec2(0.0, o.y))) * 0.12;\n"
        "        sum += (texture(texture0, fragTexCoord + o) + texture(texture0, fragTexCoord - o) + texture(texture0, fragTexCoord + vec2(o.x, -o.y)) + texture(texture0, fragTexCoord + vec2(-o.x, o.y))) * 0.03;\n"
        "        color = sum;\n"
        "    }\n"
        "    finalColor = color * colDiffuse * fragColor;\n"
        "}\n";
    g_blurShader = LoadShaderFromMemory(vs, fs);
    if (g_blurShader.id != 0)
    {
        g_blurTexelLoc = GetShaderLocation(g_blurShader, "texelSize");
        g_blurAmountLoc = GetShaderLocation(g_blurShader, "blurAmount");
        g_blurReady = true;
    }
    else
    {
        TraceLog(LOG_WARNING, "Low-health blur shader could not be loaded; blur is off");
    }
}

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

// Borderless fullscreen: the game fills the monitor like fullscreen, but it is
// a normal window. It is not exclusive and not always on top, so Alt+Tab and
// other open windows work as usual.
static bool g_borderless = false;
static Rectangle g_windowedRect = { 0.0f, 0.0f, 1280.0f, 720.0f }; // normal window size and place

static void SetBorderlessFullscreen(bool on)
{
    if (on == g_borderless)
        return;
    if (on)
    {
        // Remember the normal window so leaving fullscreen puts it back.
        Vector2 pos = GetWindowPosition();
        g_windowedRect = { pos.x, pos.y, (float)GetScreenWidth(), (float)GetScreenHeight() };

        int monitor = GetCurrentMonitor();
        Vector2 monitorPos = GetMonitorPosition(monitor);
        int monitorW = GetMonitorWidth(monitor);
        int monitorH = GetMonitorHeight(monitor);

        // No frame, no always-on-top: the game stays a plain window at the
        // size of the monitor.
        SetWindowState(FLAG_WINDOW_UNDECORATED);
        ClearWindowState(FLAG_WINDOW_TOPMOST);
        SetWindowSize(monitorW, monitorH);
        SetWindowPosition((int)monitorPos.x, (int)monitorPos.y);
        g_borderless = true;
    }
    else
    {
        ClearWindowState(FLAG_WINDOW_UNDECORATED);
        SetWindowSize((int)g_windowedRect.width, (int)g_windowedRect.height);
        SetWindowPosition((int)g_windowedRect.x, (int)g_windowedRect.y);
        g_borderless = false;
    }
}

static void SaveCurrentWorld(Game& game)
{
    if (game.mpConnected && !game.hostingWorld)
        return; // a joined world belongs to the host
    if (game.currentWorldName.empty())
        return;
    if (SaveWorld(game, game.currentWorldName))
    {
        game.saveToastTimer = 2.5f;
    }
}

// Command line options used for automated local tests (two game windows on
// one computer). Normal players start the game without any option.
struct DevOptions
{
    bool windowed = false;
    bool mute = false;
    std::string devName;
    std::string devHost;   // --dev-host <world>  or  --dev-create <new world>
    bool devCreate = false;
    std::string devJoin;   // --dev-join <ip:port>
    int devJoinPort = 47777;
    float devLeave = -1.0f; // --dev-leave <seconds>: host leaves the world, then quits
};

static DevOptions ParseDevOptions(int argc, char** argv)
{
    DevOptions o;
    for (int i = 1; i < argc; i++)
    {
        std::string a = argv[i];
        auto next = [&]() -> std::string { return (i + 1 < argc) ? argv[++i] : ""; };
        if (a == "--windowed") o.windowed = true;
        else if (a == "--mute") o.mute = true;
        else if (a == "--dev-name") o.devName = next();
        else if (a == "--dev-host") { o.devHost = next(); o.devCreate = false; }
        else if (a == "--dev-create") { o.devHost = next(); o.devCreate = true; }
        else if (a == "--dev-join")
        {
            std::string target = next();
            size_t colon = target.rfind(':');
            if (colon != std::string::npos)
            {
                o.devJoin = target.substr(0, colon);
                o.devJoinPort = std::atoi(target.substr(colon + 1).c_str());
            }
            else
            {
                o.devJoin = target;
                o.devJoinPort = 47777;
            }
        }
        else if (a == "--dev-leave") o.devLeave = (float)std::atof(next().c_str());
    }
    return o;
}

int main(int argc, char** argv)
{
    const int screenWidth = DESIGN_WIDTH;
    const int screenHeight = DESIGN_HEIGHT;
    DevOptions dev = ParseDevOptions(argc, argv);
    bool devLocal = !dev.devHost.empty() || !dev.devJoin.empty();

    LoadSettings();

    // VSync can only be set before the window is created, so this setting
    // applies on the next launch.
    if (GetSettings().vsync)
        SetConfigFlags(FLAG_VSYNC_HINT);

    std::string windowTitle = std::string("Xenoterra ") + Styles::game_version;
    int windowedW = 1280;
    int windowedH = 720;
    InitWindow(windowedW, windowedH, windowTitle.c_str());
    {
        // Start the normal window in the middle of the monitor.
        int monitor = GetCurrentMonitor();
        Vector2 monitorPos = GetMonitorPosition(monitor);
        int monitorW = GetMonitorWidth(monitor);
        int monitorH = GetMonitorHeight(monitor);
        SetWindowPosition((int)monitorPos.x + (monitorW - windowedW) / 2, (int)monitorPos.y + (monitorH - windowedH) / 2);
        g_windowedRect = { (float)GetWindowPosition().x, (float)GetWindowPosition().y, (float)windowedW, (float)windowedH };
    }
    if (!dev.windowed)
        SetBorderlessFullscreen(true);
    SetTargetFPS(GetSettings().maxFps);
    int appliedMaxFps = GetSettings().maxFps;
    bool showFps = false;
    SetExitKey(KEY_NULL);

    AudioInit();
    AudioSetVolumes(GetSettings().masterVolume, GetSettings().effectsVolume);
    if (dev.mute)
        AudioSetVolumes(0.0f, 0.0f);

    Game game;
    currentGame = &game;
    game.target = LoadRenderTexture(DESIGN_WIDTH, DESIGN_HEIGHT);
    SetTextureFilter(game.target.texture, TEXTURE_FILTER_BILINEAR);
    SunLight::Init();
    GodRays::Init(game.target);
    InitBlurShader();
    Terrain::SetSceneShader(SunLight::TerrainShader());
    InitGame(game);
    if (!devLocal)
        AccountStartup(game.account);

    // Local test start (loopback only, no account needed).
    if (devLocal)
    {
        std::string devName = dev.devName.empty() ? (dev.devHost.empty() ? "Tester" : "Host") : dev.devName;
        MultiplayerSetDevLocal(true, devName);
        bool ok = true;
        if (!dev.devHost.empty())
        {
            ok = MultiplayerDevHost(game, dev.devHost, dev.devCreate);
            TraceLog(LOG_INFO, "DEV: host \"%s\" as %s -> %s", dev.devHost.c_str(), devName.c_str(), ok ? "started" : "FAILED");
        }
        else
        {
            ok = MultiplayerDevJoin(game, dev.devJoin, dev.devJoinPort);
            TraceLog(LOG_INFO, "DEV: join %s:%d as %s -> %s", dev.devJoin.c_str(), dev.devJoinPort, devName.c_str(), ok ? "started" : "FAILED");
        }
        if (!ok)
            game.running = false;
    }

    float devClock = 0.0f;
    float devQuitClock = -1.0f;
    float screenshotToast = 0.0f;

    while (game.running && !WindowShouldClose())
    {
        float frameTime = GetFrameTime();
        if (frameTime > 0.1f) frameTime = 0.1f;
        if (screenshotToast > 0.0f)
            screenshotToast -= frameTime;

        // When another window has focus (Snipping Tool, a screenshot app, or
        // any other window), free the mouse and keep the last frame on screen.
        // The world stops, so the screenshot shows a clean, still picture.
        if (!devLocal && !IsWindowFocused())
        {
            if (game.cursorHidden)
            {
                EnableCursor();
                game.cursorHidden = false;
            }
            PollInputEvents();
            WaitTime(0.03);
            continue;
        }

        if (IsKeyPressed(KEY_F11))
        {
            SetBorderlessFullscreen(!g_borderless);
        }

        // F3 turns the frames-per-second counter on and off.
        if (IsKeyPressed(KEY_F3))
        {
            showFps = !showFps;
        }

        // A new frame limit from Settings applies at once.
        if (GetSettings().maxFps != appliedMaxFps)
        {
            appliedMaxFps = GetSettings().maxFps;
            SetTargetFPS(appliedMaxFps);
        }

        Viewport viewport = ComputeViewport();
        ApplyMouseTransform(viewport);
        InputUpdate(frameTime, !game.cursorHidden);

        // A test window started by a script can report Escape as held down.
        // Never let that pause the automated test run.
        if (devLocal && game.state == GameState::Paused && devQuitClock < 0.0f)
            game.state = GameState::Playing;

        // Automated local test: the host leaves the world (like Exit to Menu)
        // after the given time, then the game quits.
        if (dev.devLeave > 0.0f)
        {
            devClock += frameTime;
            if (devQuitClock < 0.0f && devClock >= dev.devLeave && game.state == GameState::Playing && game.hostingWorld)
            {
                TraceLog(LOG_INFO, "DEV: host leaving the world now");
                if (!game.currentWorldName.empty())
                    SaveWorld(game, game.currentWorldName);
                MultiplayerLeave(game);
                ResetWorld(game);
                game.state = GameState::Multiplayer;
                devQuitClock = 0.0f;
            }
            if (devQuitClock >= 0.0f)
            {
                devQuitClock += frameTime;
                if (devQuitClock >= 1.0f)
                    game.running = false;
            }
        }

        if (game.saveToastTimer > 0.0f)
        {
            game.saveToastTimer -= frameTime;
            if (game.saveToastTimer < 0.0f) game.saveToastTimer = 0.0f;
        }

        if (!devLocal)
            AccountAutoSync(game.account, frameTime);

        if (game.state == GameState::Playing || game.state == GameState::Multiplayer || game.state == GameState::Dead)
        {
            MultiplayerUpdate(game, frameTime);
        }

        if (game.state == GameState::Playing)
        {
            bool busyPanel = game.mapOpen || game.craftingOpen || game.mpPanelOpen || game.chatTyping;
            if (ActionPressed(GameAction::Map) && !game.craftingOpen && !game.mpPanelOpen && !game.chatTyping)
            {
                game.mapOpen = !game.mapOpen;
                AudioPlay(GameSound::Click);
            }
            if (ActionPressed(GameAction::Craft) && !game.mapOpen && !game.mpPanelOpen && !game.chatTyping && !game.inventory.storageOpen && !game.inventory.isHolding)
            {
                game.craftingOpen = !game.craftingOpen;
                AudioPlay(GameSound::Click);
            }
            if (ActionPressed(GameAction::Players) && !busyPanel && !game.inventory.storageOpen && !game.inventory.isHolding &&
                (game.hostingWorld || game.mpConnected))
            {
                game.mpPanelOpen = true;
            }
            if (ActionPressed(GameAction::Chat) && !busyPanel && !game.inventory.storageOpen && !game.inventory.isHolding &&
                (game.hostingWorld || game.mpConnected))
            {
                game.chatTyping = true;
                game.chatInput[0] = '\0';
            }

            // Local test: a freshly spawned test window can report a stray
            // Escape on its first frames; ignore pause for the first second.
            bool ignorePause = devLocal && devClock < 1.0f;
            if (!ignorePause && (EscapePressedOnce() || PadPausePressed()))
            {
                if (game.chatTyping)
                {
                    game.chatTyping = false;
                    game.chatInput[0] = '\0';
                }
                else if (game.mpPanelOpen)
                {
                    game.mpPanelOpen = false;
                }
                else if (game.craftingOpen)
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
                if (IsKeyPressed(KEY_F5) && !game.chatTyping)
                {
                    SaveCurrentWorld(game);
                }
                // While an overlay is open the world is on hold.
                if (!game.mapOpen && !game.craftingOpen && !game.mpPanelOpen && !game.chatTyping)
                {
                    UpdateGameplay(game, screenWidth, screenHeight);
                }
            }
        }
        else if (game.state == GameState::Paused)
        {
            if (game.settingsOpen)
            {
                if ((EscapePressedOnce() || PadPausePressed()) && !SettingsCapturingInput())
                    game.settingsOpen = false;
            }
            else if (EscapePressedOnce() || PadPausePressed())
            {
                game.state = GameState::Playing;
            }
        }

        // Determine cursor visibility: inventory active OR game not in Playing state
        bool cursorShouldBeVisible = game.inventory.storageOpen || game.inventory.isHolding || game.mapOpen || game.craftingOpen || game.accountOpen || game.mpPanelOpen || game.chatTyping || game.settingsOpen || (game.state != GameState::Playing);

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
        if (game.state == GameState::Playing || game.state == GameState::Paused)
        {
            ClearBackground(Sky::BackgroundColor(game.worldTime));
            Sky::DrawSkyGradient(game.player, game.worldTime, screenWidth, screenHeight);
        }
        else if (game.state == GameState::Dead)
            ClearBackground(BLACK);
        else
            ClearBackground(SKYBLUE);

        if (game.state == GameState::MainMenu)
        {
            MainMenuAction action = DrawMainMenu(screenWidth, screenHeight);

            if (game.settingsOpen)
            {
                DrawSettingsOverlay(game, screenWidth, screenHeight);
                if ((EscapePressedOnce() || PadPausePressed()) && !SettingsCapturingInput())
                    game.settingsOpen = false;
            }
            else if (game.accountOpen)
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
            else if (action == MainMenuAction::Settings)
            {
                game.settingsOpen = true;
            }
            else if (action == MainMenuAction::Multiplayer)
            {
                game.state = GameState::Multiplayer;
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
        else if (game.state == GameState::Multiplayer)
        {
            DrawMultiplayerScreen(game, screenWidth, screenHeight);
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
                        // A dead player who rejoins sees the death screen again.
                        game.state = game.player.dead ? GameState::Dead : GameState::Playing;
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
        else if (game.state == GameState::Dead)
        {
            // Black screen with the death screen on top at once.
            DeathMenuAction action = DrawDeathScreen(screenWidth, screenHeight);
            if (action == DeathMenuAction::Respawn)
            {
                RespawnPlayer(game);
            }
            else if (action == DeathMenuAction::MainMenu)
            {
                if (!game.currentWorldName.empty() && (!game.mpConnected || game.hostingWorld))
                    SaveWorld(game, game.currentWorldName);
                MultiplayerLeave(game);
                ResetWorld(game);
                game.state = GameState::MainMenu;
                selectedWorldIndex = -1;
            }
        }
        else
        {
            DrawGameScene(game, screenWidth, screenHeight);

            if (game.state == GameState::Playing)
            {
                DrawChatOverlay(game, screenWidth, screenHeight);
            }

            if (game.mpPanelOpen && game.state == GameState::Playing)
            {
                DrawMpPanel(game, screenWidth, screenHeight);
            }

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
                if (game.settingsOpen)
                {
                    DrawSettingsOverlay(game, screenWidth, screenHeight);
                }
                else
                {
                    PauseMenuAction action = DrawPauseMenu(screenWidth, screenHeight);

                    if (action == PauseMenuAction::Resume)
                    {
                        game.state = GameState::Playing;
                    }
                    else if (action == PauseMenuAction::OpenSettings)
                    {
                        game.settingsOpen = true;
                    }
                    else if (action == PauseMenuAction::ExitToMenu)
                    {
                        // Save world before exiting (host saves its own world; a joined world is not saved here)
                        if (!game.currentWorldName.empty() && (!game.mpConnected || game.hostingWorld))
                        {
                            SaveWorld(game, game.currentWorldName);
                        }
                        MultiplayerLeave(game);
                        ResetWorld(game);
                        game.state = GameState::MainMenu;
                        selectedWorldIndex = -1;
                    }
                    else if (action == PauseMenuAction::ToggleFriends)
                    {
                        game.friendsAllowed = !game.friendsAllowed;
                    }
                    else if (action == PauseMenuAction::OpenMpPanel)
                    {
                        game.mpPanelOpen = true;
                        game.state = GameState::Playing;
                    }
                    else if (action == PauseMenuAction::Quit)
                    {
                        // Save before quitting so progress is not lost.
                        SaveCurrentWorld(game);
                        MultiplayerLeave(game);
                        game.running = false;
                    }
                }
            }
        }

        // F3 performance panel (shown on top of every screen).
        if (showFps)
        {
            int fps = GetFPS();
            const Settings& perf = GetSettings();
            char limitText[24];
            if (perf.maxFps > 0)
                std::snprintf(limitText, sizeof(limitText), "%d", perf.maxFps);
            else
                std::snprintf(limitText, sizeof(limitText), "Unlimited");
            char fpsText[128];
            std::snprintf(fpsText, sizeof(fpsText), "FPS %d  |  %.1f ms  |  Limit %s  |  VSync %s",
                fps, frameTime * 1000.0f, limitText, perf.vsync ? "ON" : "OFF");
            int fpsW = MeasureText(fpsText, 22);
            DrawRectangle(16, 16, fpsW + 24, 40, Color{ 12, 16, 30, 190 });
            DrawRectangleLines(16, 16, fpsW + 24, 40, Color{ 120, 150, 210, 220 });
            DrawText(fpsText, 28, 25, 22, fps >= 30 ? Color{ 160, 240, 180, 255 } : Color{ 255, 170, 140, 255 });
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

        // Real sun rays: built from the scene depth of this frame, so objects
        // in front of the sun stop the rays at their edge.
        bool showRays = (game.state == GameState::Playing || game.state == GameState::Paused) && !game.player.dead;
        if (showRays)
            GodRays::Render(game.player, game.worldTime);

        BeginDrawing();
        ClearBackground(BLACK);
        Rectangle source = { 0.0f, 0.0f, (float)game.target.texture.width, -(float)game.target.texture.height };

        // Low health: the picture zooms a little and blurs more with each
        // heartbeat, on the same beat phase as the sound and the red pulse.
        float severity = 0.0f;
        if ((game.state == GameState::Playing || game.state == GameState::Paused) && !game.player.dead)
            severity = LowHealthSeverity(game.player);
        float pulse = HeartbeatPulse(game.player.heartPhase) * severity;
        float zoom = 1.0f + (0.012f + 0.030f * pulse) * severity;
        float destW = DESIGN_WIDTH * viewport.scale;
        float destH = DESIGN_HEIGHT * viewport.scale;
        Rectangle dest = {
            viewport.offsetX - destW * (zoom - 1.0f) * 0.5f,
            viewport.offsetY - destH * (zoom - 1.0f) * 0.5f,
            destW * zoom,
            destH * zoom
        };
        bool useBlur = g_blurReady && severity > 0.001f;
        if (useBlur)
        {
            float texel[2] = { 1.0f / (float)DESIGN_WIDTH, 1.0f / (float)DESIGN_HEIGHT };
            float amount = 1.2f + 4.2f * severity + 3.0f * pulse;
            SetShaderValue(g_blurShader, g_blurTexelLoc, texel, SHADER_UNIFORM_VEC2);
            SetShaderValue(g_blurShader, g_blurAmountLoc, &amount, SHADER_UNIFORM_FLOAT);
            BeginShaderMode(g_blurShader);
        }
        DrawTexturePro(game.target.texture, source, dest, Vector2{ 0.0f, 0.0f }, 0.0f, WHITE);
        if (useBlur)
            EndShaderMode();

        // Rays sit on top of the scene, in the same screen rectangle.
        if (showRays)
            GodRays::Draw(dest, Sky::SunColor(game.worldTime));

        // F12 saves the picture of this frame. The toast is drawn after the
        // capture, so it never appears in the screenshot itself.
        if (IsKeyPressed(KEY_F12))
        {
            std::string shotPath = NewScreenshotPath();
            bool saved = SaveGameScreenshot(shotPath);
            screenshotToast = saved ? 2.5f : 0.0f;
            std::printf("SCREENSHOT: %s -> %s\n", shotPath.c_str(), saved ? "ok" : "failed");
        }
        if (screenshotToast > 0.0f)
        {
            const char* toast = "Screenshot saved";
            int toastWidth = MeasureText(toast, 24);
            DrawRectangle(screenWidth / 2 - toastWidth / 2 - 16, 24, toastWidth + 32, 44, Color{ 20, 26, 44, 220 });
            DrawRectangleLines(screenWidth / 2 - toastWidth / 2 - 16, 24, toastWidth + 32, 44, Color{ 120, 150, 210, 255 });
            DrawText(toast, screenWidth / 2 - toastWidth / 2, 34, 24, RAYWHITE);
        }

        EndDrawing();
        if (devLocal)
            std::fflush(stdout);
    }

    // Closing the window (or any quit path) while in a world must save it.
    if (!game.currentWorldName.empty() &&
        (!game.mpConnected || game.hostingWorld) &&
        (game.state == GameState::Playing || game.state == GameState::Paused || game.state == GameState::Dead))
    {
        SaveWorld(game, game.currentWorldName);
    }
    MultiplayerLeave(game);

    AccountShutdown(game.account);
    AudioShutdown();
    Terrain::Unload();
    SunLight::Unload();
    GodRays::Unload();
    if (g_blurReady) UnloadShader(g_blurShader);
    UnloadRenderTexture(game.target);
    CloseWindow();
    return 0;
}
