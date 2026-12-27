#include "multiplayer_ui.h"
#include "ui.h"
#include "styles.h"
#include "../systems/account.h"
#include "../systems/multiplayer.h"
#include "../systems/net.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

static std::string FitLabel(const std::string& text, int fontSize, int maxWidth)
{
    if (MeasureText(text.c_str(), fontSize) <= maxWidth)
        return text;
    std::string cut = text;
    while (cut.size() > 3 && MeasureText((cut + "...").c_str(), fontSize) > maxWidth)
        cut.pop_back();
    return cut + "...";
}

static std::string ShortId(const std::string& uid)
{
    return uid.size() > 10 ? uid.substr(0, 8) + "..." : uid;
}

static std::string FindName(const AccountView& view, const Game& game, const std::string& uid)
{
    for (const auto& f : view.friends) if (f.uid == uid) return f.username;
    for (const auto& b : view.blocked) if (b.uid == uid) return b.username;
    for (const auto& r : game.remotePlayers) if (r.uid == uid) return r.name;
    return ShortId(uid);
}

static std::string FindFriendName(const AccountView& view, const std::string& uid)
{
    for (const auto& f : view.friends) if (f.uid == uid) return f.username;
    return ShortId(uid);
}

static bool DrawTextField(Rectangle box, const char* text, bool active, int fontSize = 22)
{
    Vector2 mouse = PointerPos();
    bool hovered = CheckCollisionPointRec(mouse, box);
    DrawRectangleRounded(box, 0.25f, 8, Color{ 240, 245, 255, 255 });
    DrawRectangleRoundedLinesEx(box, 0.25f, 8, active ? 2.5f : 1.5f, active ? Color{ 90, 170, 255, 255 } : Color{ 110, 126, 162, 255 });
    DrawText(text, (int)box.x + 12, (int)(box.y + box.height / 2 - fontSize / 2 - 1), fontSize, Color{ 18, 22, 34, 255 });
    if (active && ((int)(GetTime() * 2.0) % 2 == 0))
    {
        int tw = MeasureText(text, fontSize);
        DrawText("|", (int)box.x + 12 + tw, (int)(box.y + box.height / 2 - fontSize / 2 - 1), fontSize, Color{ 18, 22, 34, 255 });
    }
    return hovered && PointerPressed();
}

static void TypeChars(char* buffer, int capacity)
{
    int ch = GetCharPressed();
    while (ch != 0)
    {
        int len = (int)std::strlen(buffer);
        if (ch >= 32 && ch < 127 && len < capacity - 1)
        {
            buffer[len] = (char)ch;
            buffer[len + 1] = '\0';
        }
        ch = GetCharPressed();
    }
    if (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE))
    {
        int len = (int)std::strlen(buffer);
        if (len > 0) buffer[len - 1] = '\0';
    }
}

void DrawMultiplayerScreen(Game& game, int screenWidth, int screenHeight)
{
    DrawVGradient(Styles::MenuBgTop, Styles::MenuBgBottom, screenWidth, screenHeight);
    DrawTextShadowed("Multiplayer", screenWidth / 2 - MeasureText("Multiplayer", 52) / 2, 54, 52, RAYWHITE);

    static int selectedWorld = -1;
    static char ipInput[64] = "";
    static char portInput[8] = "47777";
    static int focus = 0; // 0 none, 1 ip, 2 port
    static std::string error;
    static float lobbyTimer = 0.0f;

    AccountView view = AccountGetView(game.account);
    bool canPlay = view.signedIn && view.verified;

    if (!view.signedIn)
        DrawText("Sign in from the Account menu first. An account is required to play multiplayer.",
            screenWidth / 2 - MeasureText("Sign in from the Account menu first. An account is required to play multiplayer.", 22) / 2, 128, 22, Color{ 255, 205, 130, 255 });
    else if (!view.verified)
        DrawText("Verify your email on panategwahub to host or join worlds.",
            screenWidth / 2 - MeasureText("Verify your email on panategwahub to host or join worlds.", 22) / 2, 128, 22, Color{ 255, 205, 130, 255 });
    else
    {
        std::string who = "Signed in as " + view.username + " (ready for multiplayer)";
        DrawText(who.c_str(), screenWidth / 2 - MeasureText(who.c_str(), 22) / 2, 128, 22, Color{ 150, 225, 160, 255 });
    }

    const int panelW = 760;
    const int panelH = 640;
    const int panelY = 190;
    const int leftX = 150;
    const int rightX = screenWidth - 150 - panelW;

    // ---- Host column ----
    DrawPanelBox(Rectangle{ (float)leftX, (float)panelY, (float)panelW, (float)panelH }, Color{ 24, 31, 54, 238 }, Styles::PanelBorder);
    DrawText("Host a world", leftX + 28, panelY + 20, 32, RAYWHITE);
    DrawText("Pick one of your worlds and open it for other players.", leftX + 28, panelY + 60, 19, Color{ 180, 195, 225, 255 });

    std::vector<WorldData> worlds = GetWorldList();
    if (selectedWorld < 0 || selectedWorld >= (int)worlds.size())
        selectedWorld = worlds.empty() ? -1 : 0;
    int listY = panelY + 100;
    if (worlds.empty())
        DrawText("No worlds yet. Create one from Play first.", leftX + 28, listY + 10, 22, Color{ 190, 200, 225, 255 });
    for (int i = 0; i < (int)worlds.size() && i < 6; i++)
    {
        Rectangle row = { (float)(leftX + 28), (float)(listY + i * 54), (float)(panelW - 56), 44.0f };
        bool chosen = (i == selectedWorld);
        DrawRectangleRounded(row, 0.3f, 8, chosen ? Color{ 66, 104, 176, 255 } : Color{ 38, 48, 78, 255 });
        DrawRectangleRoundedLinesEx(row, 0.3f, 8, 1.5f, chosen ? Color{ 150, 190, 255, 255 } : Color{ 66, 80, 118, 255 });
        DrawText(FitLabel(worlds[i].name, 24, panelW - 100).c_str(), (int)row.x + 16, (int)row.y + 9, 24, RAYWHITE);
        if (CheckCollisionPointRec(PointerPos(), row) && PointerPressed())
        {
            selectedWorld = i;
            error.clear();
            AudioPlay(GameSound::Click);
        }
    }
    if (worlds.size() > 6)
        DrawText(TextFormat("and %d more...", (int)worlds.size() - 6), leftX + 28, listY + 6 * 54 + 2, 18, Color{ 160, 175, 205, 255 });

    Rectangle hostBtn = { (float)(leftX + 28), (float)(panelY + panelH - 140), 300.0f, 54.0f };
    bool hostClicked = DrawUiButton(hostBtn, "Host World", canPlay && selectedWorld >= 0 ? Color{ 88, 190, 120, 255 } : Color{ 110, 116, 130, 255 });
    if (hostClicked && canPlay && selectedWorld >= 0)
    {
        error.clear();
        std::string err;
        if (!MultiplayerHostWorld(game, worlds[selectedWorld].name, err))
            error = err;
        if (error.empty())
            return;
    }
    else if (hostClicked)
    {
        error = !canPlay ? "Sign in with a verified account first." : "Select a world.";
    }

    std::string portNote = std::string("Port ") + std::to_string(MultiplayerPort()) + " (change it in Settings).";
    const char* hostNote1 = "Keep the game open while you host: your computer runs the world.";
    const char* hostNote2 = "With handoff ON, another player becomes host when you leave.";
    const char* hostNote3 = "In game press P for players, kick, ban, whitelist and handoff.";
    DrawText(portNote.c_str(), leftX + 28, panelY + panelH - 100, 18, Color{ 165, 182, 214, 255 });
    DrawText(hostNote1, leftX + 28, panelY + panelH - 78, 18, Color{ 165, 182, 214, 255 });
    DrawText(hostNote2, leftX + 28, panelY + panelH - 54, 18, Color{ 165, 182, 214, 255 });
    DrawText(hostNote3, leftX + 28, panelY + panelH - 30, 18, Color{ 165, 182, 214, 255 });

    // ---- Join column ----
    DrawPanelBox(Rectangle{ (float)rightX, (float)panelY, (float)panelW, (float)panelH }, Color{ 24, 31, 54, 238 }, Styles::PanelBorder);
    DrawText("Join a world", rightX + 28, panelY + 20, 32, RAYWHITE);
    DrawText("Open worlds appear here while their host is in game.", rightX + 28, panelY + 60, 19, Color{ 180, 195, 225, 255 });

    lobbyTimer += GetFrameTime();
    if (lobbyTimer >= 4.0f)
    {
        lobbyTimer = 0.0f;
        if (view.signedIn)
            AccountRefreshLobbies(game.account);
    }
    if (!view.lobbyStatus.empty())
        DrawText(FitLabel(view.lobbyStatus, 18, panelW - 56).c_str(), rightX + 28, panelY + 90, 18, Color{ 255, 180, 150, 255 });

    int openY = panelY + 118;
    int shownLobbies = 0;
    for (const AccountLobby& lobby : view.lobbies)
    {
        if (shownLobbies >= 5) break;
        Rectangle row = { (float)(rightX + 28), (float)(openY + shownLobbies * 62), (float)(panelW - 56), 52.0f };
        DrawRectangleRounded(row, 0.25f, 8, Color{ 38, 48, 78, 255 });
        DrawRectangleRoundedLinesEx(row, 0.25f, 8, 1.5f, Color{ 66, 80, 118, 255 });
        std::string title = lobby.worldName + "  -  " + lobby.ownerName + "  (" + std::to_string(lobby.players) + " online)";
        if (lobby.whitelistOnly) title += "  [Whitelist]";
        DrawText(FitLabel(title, 21, panelW - 210).c_str(), (int)row.x + 14, (int)row.y + 14, 21, RAYWHITE);
        Rectangle joinBtn = { row.x + row.width - 116, row.y + 7, 104.0f, 38.0f };
        if (DrawUiButton(joinBtn, "Join", canPlay ? Color{ 110, 180, 245, 255 } : Color{ 110, 116, 130, 255 }))
        {
            if (canPlay)
            {
                error.clear();
                std::string err;
                if (!MultiplayerJoin(game, lobby.ip, lobby.port, err))
                    error = err;
                focus = 0;
            }
            else error = "Sign in with a verified account first.";
        }
        shownLobbies++;
    }
    if (shownLobbies == 0)
        DrawText("No open worlds right now. Host one, or join by IP below.", rightX + 28, openY + 8, 20, Color{ 170, 185, 215, 255 });

    int directY = panelY + panelH - 168;
    DrawText("Join by IP address", rightX + 28, directY, 24, RAYWHITE);
    DrawText("IP address", rightX + 28, directY + 36, 18, Color{ 180, 195, 225, 255 });
    Rectangle ipBox = { (float)(rightX + 28), (float)(directY + 60), 440.0f, 44.0f };
    if (DrawTextField(ipBox, ipInput, focus == 1)) { focus = 1; error.clear(); }
    Rectangle portBox = { (float)(rightX + 488), (float)(directY + 36), 100.0f, 44.0f };
    DrawText("Port", rightX + 488, directY + 12, 18, Color{ 180, 195, 225, 255 });
    if (DrawTextField(portBox, portInput, focus == 2)) { focus = 2; error.clear(); }
    Rectangle directBtn = { (float)(rightX + 604), (float)(directY + 36), 128.0f, 44.0f };
    if (DrawUiButton(directBtn, "Join", canPlay ? Color{ 110, 180, 245, 255 } : Color{ 110, 116, 130, 255 }))
    {
        if (!canPlay) error = "Sign in with a verified account first.";
        else
        {
            error.clear();
            std::string err;
            if (!MultiplayerJoin(game, ipInput, std::atoi(portInput), err))
                error = err;
            focus = 0;
        }
    }
    if (focus == 1) TypeChars(ipInput, (int)sizeof(ipInput));
    else if (focus == 2)
    {
        TypeChars(portInput, (int)sizeof(portInput));
        for (char* p = portInput; *p; ++p) if (*p < '0' || *p > '9') *p = '0';
    }

    std::string status = MultiplayerGetStatus();
    if (status.empty()) status = error;
    if (!status.empty())
    {
        Rectangle box = { (float)(screenWidth / 2 - 460), 880.0f, 920.0f, 50.0f };
        DrawRectangleRounded(box, 0.25f, 8, Color{ 22, 28, 48, 235 });
        DrawText(FitLabel(status, 22, 880).c_str(), screenWidth / 2 - MeasureText(FitLabel(status, 22, 880).c_str(), 22) / 2, 893, 22, Color{ 255, 215, 150, 255 });
    }

    Rectangle backBtn = { (float)leftX, (float)(screenHeight - 90), 240.0f, 48.0f };
    if (DrawUiButton(backBtn, "Back"))
    {
        MultiplayerLeave(game);
        game.state = GameState::MainMenu;
    }
    else if (IsKeyPressed(KEY_ESCAPE))
    {
        MultiplayerLeave(game);
        game.state = GameState::MainMenu;
    }
}

void DrawMpPanel(Game& game, int screenWidth, int screenHeight)
{
    DrawRectangle(0, 0, screenWidth, screenHeight, Color{ 4, 8, 20, 190 });
    const int panelW = 1220;
    const int panelH = 800;
    Rectangle panel = { (float)((screenWidth - panelW) / 2), (float)((screenHeight - panelH) / 2), (float)panelW, (float)panelH };
    DrawPanelBox(panel, Color{ 22, 28, 48, 250 }, Styles::PanelBorder, 0.05f, 3.0f);
    DrawText(game.hostingWorld ? "Players & Access" : "Players", (int)panel.x + 32, (int)panel.y + 22, 38, RAYWHITE);
    DrawText("Press Esc or P to close", (int)(panel.x + panelW - 32 - MeasureText("Press Esc or P to close", 20)), (int)panel.y + 32, 20, Color{ 170, 185, 215, 255 });

    AccountView view = AccountGetView(game.account);
    Rectangle closeBtn = { panel.x + panelW - 190, panel.y + panelH - 68, 158.0f, 46.0f };
    if (DrawUiButton(closeBtn, "Close") || IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_P))
    {
        game.mpPanelOpen = false;
        return;
    }

    if (!game.hostingWorld)
    {
        // Client: show who is in the world and let the player leave.
        DrawText("Players in this world", (int)panel.x + 32, (int)panel.y + 86, 28, RAYWHITE);
        int y = (int)panel.y + 132;
        DrawText("You", (int)panel.x + 40, y, 24, Color{ 150, 225, 160, 255 });
        y += 42;
        for (const auto& remote : game.remotePlayers)
        {
            DrawText(remote.name.c_str(), (int)panel.x + 40, y, 24, RAYWHITE);
            y += 40;
        }
        if (game.remotePlayers.empty())
            DrawText("Nobody else is here right now.", (int)panel.x + 40, y, 22, Color{ 175, 190, 220, 255 });
        if (MultiplayerIsRedirecting())
            DrawText("The host left. Reconnecting to the new host...", (int)panel.x + 32, (int)panel.y + 100, 22, Color{ 255, 210, 140, 255 });
        Rectangle leaveBtn = { panel.x + 32, panel.y + panelH - 68, 240.0f, 46.0f };
        if (DrawUiButton(leaveBtn, "Leave World", Color{ 236, 150, 150, 255 }))
        {
            MultiplayerLeave(game);
            ResetWorld(game);
            game.mpPanelOpen = false;
            game.state = GameState::MainMenu;
        }
        return;
    }

    // Host settings: whitelist, handoff after leave, open-world list.
    float topY = panel.y + 74.0f;
    Rectangle wlBtn = { panel.x + 32, topY, 280.0f, 44.0f };
    if (DrawUiButton(wlBtn, game.mpWhitelistOnly ? "Whitelist only: ON" : "Whitelist only: OFF",
        game.mpWhitelistOnly ? Color{ 88, 190, 120, 255 } : Color{ 214, 224, 240, 255 }))
    {
        game.mpWhitelistOnly = !game.mpWhitelistOnly;
    }
    Rectangle keepBtn = { panel.x + 324, topY, 300.0f, 44.0f };
    if (DrawUiButton(keepBtn, game.mpKeepOpen ? "Keep open if I leave: ON" : "Keep open if I leave: OFF",
        game.mpKeepOpen ? Color{ 88, 190, 120, 255 } : Color{ 214, 224, 240, 255 }))
    {
        game.mpKeepOpen = !game.mpKeepOpen;
    }
    Rectangle publicBtn = { panel.x + 636, topY, 290.0f, 44.0f };
    if (DrawUiButton(publicBtn, game.mpPublic ? "Open worlds list: ON" : "Open worlds list: OFF",
        game.mpPublic ? Color{ 88, 190, 120, 255 } : Color{ 214, 224, 240, 255 }))
    {
        game.mpPublic = !game.mpPublic;
        if (!game.mpPublic)
            AccountDeleteLobby(game.account);
    }
    if (!view.publicIp.empty())
    {
        std::string addr = "Your address: " + view.publicIp + ":" + std::to_string(MultiplayerPort());
        DrawText(addr.c_str(), (int)(panel.x + panelW - 32 - MeasureText(addr.c_str(), 19)), (int)topY + 12, 19, Color{ 150, 225, 160, 255 });
    }

    DrawText(game.mpWhitelistOnly ? "Only allowed players can join." : "Any verified account can join (unless banned).",
        (int)panel.x + 32, (int)panel.y + 128, 19, Color{ 175, 190, 220, 255 });
    DrawText(game.mpKeepOpen ? "If you leave, another player becomes host and everyone stays connected." : "If you leave, the world closes for everyone.",
        (int)panel.x + 32, (int)panel.y + 152, 19, Color{ 175, 190, 220, 255 });
    DrawText(game.mpPublic ? "Your world is shown in the Open worlds list." : "Not listed. Others can still join with your IP and port.",
        (int)panel.x + 32, (int)panel.y + 176, 19, Color{ 175, 190, 220, 255 });

    // Left: connected players and banned players.
    int leftX = (int)panel.x + 32;
    int colW = 560;
    int y = (int)panel.y + 216;
    DrawText("Connected players", leftX, y, 28, RAYWHITE);
    y += 44;
    if (game.remotePlayers.empty())
        DrawText("No other players are connected.", leftX + 6, y, 21, Color{ 175, 190, 220, 255 });
    for (const auto& remote : game.remotePlayers)
    {
        Rectangle row = { (float)leftX, (float)y, (float)colW, 52.0f };
        DrawRectangleRounded(row, 0.25f, 8, Color{ 36, 46, 76, 255 });
        bool wl = std::find(game.mpWhitelist.begin(), game.mpWhitelist.end(), remote.uid) != game.mpWhitelist.end();
        std::string label = remote.name + (wl ? " [ok]" : "");
        DrawText(FitLabel(label, 21, 168).c_str(), leftX + 12, y + 15, 21, RAYWHITE);
        Rectangle wlToggle = { row.x + 186, row.y + 8, 90.0f, 36.0f };
        if (DrawUiButton(wlToggle, wl ? "Remove" : "Allow", wl ? Color{ 214, 224, 240, 255 } : Color{ 88, 190, 120, 255 }))
        {
            if (wl) game.mpWhitelist.erase(std::remove(game.mpWhitelist.begin(), game.mpWhitelist.end(), remote.uid), game.mpWhitelist.end());
            else if (std::find(game.mpWhitelist.begin(), game.mpWhitelist.end(), remote.uid) == game.mpWhitelist.end())
                game.mpWhitelist.push_back(remote.uid);
        }
        Rectangle hostBtn = { row.x + 282, row.y + 8, 104.0f, 36.0f };
        if (DrawUiButton(hostBtn, "Make host", Color{ 150, 190, 250, 255 }))
        {
            std::string uid = remote.uid;
            MultiplayerMakeHost(game, uid);
            return;
        }
        Rectangle kickBtn = { row.x + 392, row.y + 8, 78.0f, 36.0f };
        if (DrawUiButton(kickBtn, "Kick", Color{ 245, 205, 130, 255 }))
            MultiplayerKick(game, remote.uid, false);
        Rectangle banBtn = { row.x + 476, row.y + 8, 76.0f, 36.0f };
        if (DrawUiButton(banBtn, "Ban", Color{ 236, 150, 150, 255 }))
            MultiplayerKick(game, remote.uid, true);
        y += 58;
    }

    y += 26;
    DrawText("Banned players", leftX, y, 28, RAYWHITE);
    y += 42;
    if (game.mpBanned.empty())
        DrawText("Nobody is banned.", leftX + 6, y, 21, Color{ 175, 190, 220, 255 });
    for (size_t i = 0; i < game.mpBanned.size() && y < panel.y + panelH - 130; i++)
    {
        std::string uid = game.mpBanned[i];
        Rectangle row = { (float)leftX, (float)y, (float)colW, 44.0f };
        DrawRectangleRounded(row, 0.25f, 8, Color{ 52, 36, 46, 255 });
        DrawText(FitLabel(FindName(view, game, uid), 21, 380).c_str(), leftX + 14, y + 10, 21, RAYWHITE);
        Rectangle unbanBtn = { row.x + row.width - 118, row.y + 5, 108.0f, 34.0f };
        if (DrawUiButton(unbanBtn, "Unban", Color{ 160, 205, 245, 255 }))
        {
            game.mpBanned.erase(game.mpBanned.begin() + i);
            i--;
        }
        y += 50;
    }

    // Right: whitelist. Friends first, then any extra allowed ids.
    int rightX = leftX + colW + 32;
    int rightW = (int)panel.x + panelW - 32 - rightX;
    y = (int)panel.y + 216;
    DrawText("Whitelist", rightX, y, 28, RAYWHITE);
    y += 36;
    DrawText("Allow friends here so they can join a whitelisted world.", rightX, y, 18, Color{ 175, 190, 220, 255 });
    y += 34;
    for (const auto& friendEntry : view.friends)
    {
        if (y > panel.y + panelH - 110) break;
        bool allowed = std::find(game.mpWhitelist.begin(), game.mpWhitelist.end(), friendEntry.uid) != game.mpWhitelist.end();
        Rectangle row = { (float)rightX, (float)y, (float)rightW, 44.0f };
        DrawRectangleRounded(row, 0.25f, 8, allowed ? Color{ 40, 66, 58, 255 } : Color{ 36, 46, 76, 255 });
        DrawText(FitLabel(friendEntry.username, 21, rightW - 130).c_str(), rightX + 12, y + 10, 21, RAYWHITE);
        Rectangle btn = { row.x + row.width - 112, row.y + 5, 102.0f, 34.0f };
        if (DrawUiButton(btn, allowed ? "Remove" : "Allow", allowed ? Color{ 214, 224, 240, 255 } : Color{ 88, 190, 120, 255 }))
        {
            if (allowed) game.mpWhitelist.erase(std::remove(game.mpWhitelist.begin(), game.mpWhitelist.end(), friendEntry.uid), game.mpWhitelist.end());
            else game.mpWhitelist.push_back(friendEntry.uid);
        }
        y += 50;
    }
    // Extra whitelisted ids that are not friends.
    for (size_t i = 0; i < game.mpWhitelist.size(); i++)
    {
        if (y > panel.y + panelH - 110) break;
        std::string uid = game.mpWhitelist[i];
        bool isFriend = false;
        for (const auto& f : view.friends) if (f.uid == uid) { isFriend = true; break; }
        if (isFriend) continue;
        Rectangle row = { (float)rightX, (float)y, (float)rightW, 44.0f };
        DrawRectangleRounded(row, 0.25f, 8, Color{ 40, 66, 58, 255 });
        DrawText(FitLabel(ShortId(uid), 20, rightW - 130).c_str(), rightX + 12, y + 11, 20, RAYWHITE);
        Rectangle btn = { row.x + row.width - 112, row.y + 5, 102.0f, 34.0f };
        if (DrawUiButton(btn, "Remove", Color{ 214, 224, 240, 255 }))
        {
            game.mpWhitelist.erase(game.mpWhitelist.begin() + i);
            i--;
            continue;
        }
        y += 50;
    }
    if (view.friends.empty() && game.mpWhitelist.empty())
        DrawText("No friends to allow yet. Add friends in the Account menu.", rightX, y + 6, 20, Color{ 175, 190, 220, 255 });
}

void DrawChatOverlay(Game& game, int screenWidth, int screenHeight)
{
    if (game.chatTyping)
    {
        TypeChars(game.chatInput, (int)sizeof(game.chatInput));
        if (IsKeyPressed(KEY_ENTER))
        {
            MultiplayerSendChat(game, game.chatInput);
            game.chatInput[0] = '\0';
            game.chatTyping = false;
        }
        else if (IsKeyPressed(KEY_ESCAPE))
        {
            game.chatInput[0] = '\0';
            game.chatTyping = false;
        }
    }

    int baseY = screenHeight - 138;
    for (int i = (int)game.chatLog.size() - 1; i >= 0; i--)
    {
        const ChatEntry& entry = game.chatLog[i];
        std::string line = entry.name.empty() ? entry.text : entry.name + ": " + entry.text;
        unsigned char alpha = (unsigned char)(255 * (entry.timer < 1.0f ? entry.timer : 1.0f));
        Color textColor = entry.mine ? Color{ 170, 220, 255, alpha } : Color{ 245, 247, 252, alpha };
        Color shadow = Color{ 0, 0, 0, (unsigned char)(alpha * 3 / 4) };
        DrawText(line.c_str(), 25, baseY + 1, 22, shadow);
        DrawText(line.c_str(), 24, baseY, 22, textColor);
        baseY -= 28;
    }

    if (game.chatTyping)
    {
        Rectangle box = { (float)(screenWidth / 2 - 400), (float)(screenHeight - 150), 800.0f, 46.0f };
        DrawRectangleRounded(box, 0.25f, 8, Color{ 16, 22, 40, 235 });
        DrawRectangleRoundedLinesEx(box, 0.25f, 8, 2.0f, Color{ 120, 160, 230, 255 });
        DrawText("Say:", (int)box.x + 14, (int)box.y + 11, 22, Color{ 160, 185, 230, 255 });
        DrawText(game.chatInput, (int)box.x + 68, (int)box.y + 11, 22, RAYWHITE);
        int tw = MeasureText(game.chatInput, 22);
        if ((int)(GetTime() * 2.0) % 2 == 0)
            DrawText("|", (int)box.x + 68 + tw, (int)box.y + 11, 22, RAYWHITE);
        DrawText("Enter = send   Esc = cancel", (int)(box.x + box.width - MeasureText("Enter = send   Esc = cancel", 16) - 12), (int)(box.y + 15), 16, Color{ 150, 170, 205, 255 });
    }
    else if (game.mpConnected || game.hostingWorld)
    {
        const char* hint = "T = chat   P = players & access";
        DrawText(hint, screenWidth - MeasureText(hint, 18) - 18, screenHeight - 30, 18, Color{ 225, 232, 248, 220 });
    }
}
