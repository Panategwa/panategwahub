#include "account_panel.h"
#include "../systems/account.h"
#include "ui.h"

#include <cstdio>
#include <cstring>

static char emailInput[128] = "";
static char passwordInput[65] = "";
static int focusField = 0; // 0 = email, 1 = password

// Draws a text field and returns true when it was clicked.
static bool DrawInputField(Rectangle box, const char* text, bool active, bool secret)
{
    Vector2 mouse = GetMousePosition();
    bool hovered = CheckCollisionPointRec(mouse, box);
    DrawRectangleRec(box, active ? Color{ 245, 250, 255, 255 } : Color{ 210, 218, 232, 255 });
    DrawRectangleLinesEx(box, active ? 3.0f : 2.0f, active ? BLUE : Color{ 100, 115, 150, 255 });

    std::string shown = secret ? std::string(strlen(text), '*') : std::string(text);
    DrawText(shown.c_str(), (int)box.x + 14, (int)box.y + 14, 24, BLACK);
    if (active && ((int)(GetTime() * 2.0) % 2 == 0))
    {
        int tw = MeasureText(shown.c_str(), 24);
        DrawText("|", (int)box.x + 14 + tw, (int)box.y + 14, 24, BLACK);
    }
    return hovered && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
}

static void TypeInto(char* buffer, int capacity)
{
    int ch = GetCharPressed();
    while (ch != 0)
    {
        int len = (int)strlen(buffer);
        if (ch >= 32 && ch < 127 && len < capacity - 1)
        {
            buffer[len] = (char)ch;
            buffer[len + 1] = '\0';
        }
        ch = GetCharPressed();
    }
    if (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE))
    {
        int len = (int)strlen(buffer);
        if (len > 0) buffer[len - 1] = '\0';
    }
}

// Cuts text so it fits in maxWidth pixels.
static std::string FitText(const std::string& text, int fontSize, int maxWidth)
{
    if (MeasureText(text.c_str(), fontSize) <= maxWidth)
        return text;
    std::string cut = text;
    while (cut.size() > 3 && MeasureText((cut + "...").c_str(), fontSize) > maxWidth)
        cut.pop_back();
    return cut + "...";
}

static std::string ShortTime(const std::string& iso)
{
    // Firestore time looks like "2026-12-27T14:03:22.123Z". Show "2026-12-27 14:03".
    if (iso.size() < 16)
        return iso;
    std::string out = iso.substr(0, 16);
    out[10] = ' ';
    return out;
}

void DrawAccountPanel(Game& game, int screenWidth, int screenHeight)
{
    AccountView view = AccountGetView(game.account);

    const int panelW = 1100;
    const int panelH = 800;
    Rectangle panel = {
        (float)((screenWidth - panelW) / 2),
        (float)((screenHeight - panelH) / 2),
        (float)panelW,
        (float)panelH
    };

    DrawRectangle(0, 0, screenWidth, screenHeight, Color{ 8, 12, 26, 238 });
    DrawRectangleRec(panel, Color{ 22, 27, 40, 255 });
    DrawRectangleLinesEx(panel, 3.0f, Color{ 110, 135, 190, 255 });

    DrawText("Panategwa Hub Account", (int)panel.x + 32, (int)panel.y + 22, 36, RAYWHITE);
    const char* hint = "Press Esc to close";
    DrawText(hint, (int)(panel.x + panelW - 32 - MeasureText(hint, 22)), (int)panel.y + 30, 22, Color{ 170, 185, 215, 255 });

    if (!view.signedIn)
    {
        DrawText("Sign in with the same email and password you use on panategwahub.",
            (int)panel.x + 32, (int)panel.y + 86, 22, Color{ 190, 200, 220, 255 });
        DrawText("This syncs your friends and messages into the game.",
            (int)panel.x + 32, (int)panel.y + 116, 22, Color{ 190, 200, 220, 255 });

        int x = (int)panel.x + 120;
        int w = 520;

        DrawText("Email", x, (int)panel.y + 176, 22, RAYWHITE);
        Rectangle emailBox = { (float)x, (float)(panel.y + 206), (float)w, 54 };
        if (DrawInputField(emailBox, emailInput, focusField == 0, false))
            focusField = 0;

        DrawText("Password", x, (int)panel.y + 282, 22, RAYWHITE);
        Rectangle passwordBox = { (float)x, (float)(panel.y + 312), (float)w, 54 };
        if (DrawInputField(passwordBox, passwordInput, focusField == 1, true))
            focusField = 1;

        if (IsKeyPressed(KEY_TAB))
            focusField = 1 - focusField;
        TypeInto(focusField == 0 ? emailInput : passwordInput,
            focusField == 0 ? (int)sizeof(emailInput) : (int)sizeof(passwordInput));

        Rectangle signInBtn = { (float)x, (float)(panel.y + 392), 240, 56 };
        bool submit = DrawUiButton(signInBtn, "Sign In", view.busy ? Color{ 120, 124, 136, 255 } : Color{ 150, 220, 150, 255 });
        // Enter in either field sends the form (or moves on to the password).
        if (IsKeyPressed(KEY_ENTER))
        {
            if (focusField == 0 && passwordInput[0] == '\0')
                focusField = 1;
            else
                submit = true;
        }

        if (submit && !view.busy)
        {
            if (emailInput[0] == '\0' || passwordInput[0] == '\0')
            {
                std::lock_guard<std::mutex> lock(game.account.mutex);
                game.account.status = "Enter your email and password.";
            }
            else
            {
                AccountSignIn(game.account, emailInput, passwordInput);
            }
        }

        if (view.busy)
            DrawText("Talking to Panategwa Hub...", x, (int)panel.y + 478, 24, Color{ 170, 185, 215, 255 });
        else if (!view.status.empty())
            DrawText(FitText(view.status, 24, panelW - 2 * x + (int)panel.x).c_str(), x, (int)panel.y + 478, 24, Color{ 255, 160, 140, 255 });

        DrawText("No account yet, or forgot the password? Use the account page on the panategwahub website.",
            (int)panel.x + 32, (int)(panel.y + panelH - 50), 20, Color{ 150, 165, 195, 255 });
        return;
    }

    // ---- Signed in ----
    std::string name = view.username.empty() ? std::string("Player") : view.username;
    std::string who = "Signed in as " + name + "  (" + view.email + ")";
    DrawText(FitText(who, 26, panelW - 64).c_str(), (int)panel.x + 32, (int)panel.y + 84, 26, RAYWHITE);

    if (view.verified)
        DrawText("Email verified. Friends and messages are synced.", (int)panel.x + 32, (int)panel.y + 122, 22, Color{ 140, 225, 140, 255 });
    else
        DrawText("Email not verified. Verify it on panategwahub to sync friends and messages.",
            (int)panel.x + 32, (int)panel.y + 122, 22, Color{ 255, 200, 120, 255 });

    Rectangle refreshBtn = { panel.x + panelW - 370, panel.y + 76, 150, 46 };
    Rectangle signOutBtn = { panel.x + panelW - 206, panel.y + 76, 174, 46 };
    if (view.busy)
        DrawText("Syncing...", (int)(refreshBtn.x - 130), (int)(refreshBtn.y + 10), 22, Color{ 170, 185, 215, 255 });
    if (DrawUiButton(refreshBtn, "Refresh", Color{ 170, 200, 240, 255 }) && !view.busy)
        AccountSync(game.account);
    if (DrawUiButton(signOutBtn, "Sign Out", Color{ 240, 180, 180, 255 }))
    {
        AccountSignOut(game.account);
        return;
    }

    if (!view.status.empty())
        DrawText(FitText(view.status, 22, panelW - 64).c_str(), (int)panel.x + 32, (int)panel.y + 160, 22, Color{ 255, 160, 140, 255 });

    // Left: friends
    const int listTop = (int)panel.y + 210;
    const int leftX = (int)panel.x + 32;
    const int colW = 370;
    DrawRectangle(leftX, listTop - 10, colW, panelH - 210, Color{ 30, 36, 54, 255 });
    DrawRectangleLinesEx(Rectangle{ (float)leftX, (float)(listTop - 10), (float)colW, (float)(panelH - 210) }, 2.0f, Color{ 70, 85, 120, 255 });

    char heading[64];
    std::snprintf(heading, sizeof(heading), "Friends (%d)", (int)view.friends.size());
    DrawText(heading, leftX + 18, listTop + 6, 28, RAYWHITE);

    int rowY = listTop + 52;
    if (!view.verified)
    {
        DrawText("Verify your email on", leftX + 18, rowY, 20, Color{ 190, 200, 220, 255 });
        DrawText("panategwahub to see", leftX + 18, rowY + 28, 20, Color{ 190, 200, 220, 255 });
        DrawText("your friends here.", leftX + 18, rowY + 56, 20, Color{ 190, 200, 220, 255 });
    }
    else if (!view.busy && view.haveFriends && view.friends.empty())
    {
        DrawText("No friends yet.", leftX + 18, rowY, 22, Color{ 190, 200, 220, 255 });
        DrawText("Add friends on the panategwahub", leftX + 18, rowY + 34, 20, Color{ 150, 165, 195, 255 });
        DrawText("account page and they show up here.", leftX + 18, rowY + 60, 20, Color{ 150, 165, 195, 255 });
    }
    else
    {
        int shown = 0;
        for (const AccountFriend& friendEntry : view.friends)
        {
            if (rowY > panel.y + panelH - 90)
                break;
            DrawRectangle(leftX + 14, rowY, colW - 28, 44, Color{ 42, 50, 74, 255 });
            DrawText(FitText(friendEntry.username, 24, colW - 60).c_str(), leftX + 28, rowY + 9, 24, RAYWHITE);
            rowY += 52;
            shown++;
        }
        if (shown < (int)view.friends.size())
        {
            char more[64];
            std::snprintf(more, sizeof(more), "and %d more...", (int)view.friends.size() - shown);
            DrawText(more, leftX + 18, rowY + 4, 20, Color{ 150, 165, 195, 255 });
        }
    }

    // Right: messages
    const int rightX = leftX + colW + 24;
    const int rightW = (int)panel.x + panelW - 32 - rightX;
    DrawRectangle(rightX, listTop - 10, rightW, panelH - 210, Color{ 30, 36, 54, 255 });
    DrawRectangleLinesEx(Rectangle{ (float)rightX, (float)(listTop - 10), (float)rightW, (float)(panelH - 210) }, 2.0f, Color{ 70, 85, 120, 255 });

    int unread = 0;
    for (const AccountMessage& message : view.messages)
    {
        if (message.unread) unread++;
    }
    if (unread > 0)
        std::snprintf(heading, sizeof(heading), "Messages (%d, %d unread)", (int)view.messages.size(), unread);
    else
        std::snprintf(heading, sizeof(heading), "Messages (%d)", (int)view.messages.size());
    DrawText(heading, rightX + 18, listTop + 6, 28, RAYWHITE);

    rowY = listTop + 52;
    if (!view.verified)
    {
        DrawText("Verify your email on", rightX + 18, rowY, 20, Color{ 190, 200, 220, 255 });
        DrawText("panategwahub to see", rightX + 18, rowY + 28, 20, Color{ 190, 200, 220, 255 });
        DrawText("your messages here.", rightX + 18, rowY + 56, 20, Color{ 190, 200, 220, 255 });
    }
    else if (!view.busy && view.haveMessages && view.messages.empty())
    {
        DrawText("No messages yet.", rightX + 18, rowY, 22, Color{ 190, 200, 220, 255 });
    }
    else
    {
        int shown = 0;
        for (const AccountMessage& message : view.messages)
        {
            if (rowY > panel.y + panelH - 100)
                break;
            DrawRectangle(rightX + 14, rowY, rightW - 28, 66, message.unread ? Color{ 52, 66, 104, 255 } : Color{ 42, 50, 74, 255 });
            std::string who2 = message.kind == "direct-message" ? message.fromName : (message.kind + " - " + message.fromName);
            std::string title = (message.unread ? "* " : "") + who2;
            DrawText(FitText(title, 22, rightW - 220).c_str(), rightX + 28, rowY + 6, 22,
                message.unread ? Color{ 255, 225, 140, 255 } : Color{ 200, 210, 230, 255 });
            DrawText(ShortTime(message.createdAt).c_str(),
                rightX + rightW - 28 - MeasureText(ShortTime(message.createdAt).c_str(), 16), rowY + 10, 16, Color{ 130, 145, 175, 255 });
            DrawText(FitText(message.body, 22, rightW - 56).c_str(), rightX + 28, rowY + 34, 22, RAYWHITE);
            rowY += 72;
            shown++;
        }
        if (shown < (int)view.messages.size())
        {
            char more[64];
            std::snprintf(more, sizeof(more), "and %d more...", (int)view.messages.size() - shown);
            DrawText(more, rightX + 18, rowY + 4, 20, Color{ 150, 165, 195, 255 });
        }
    }
}
