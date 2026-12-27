#include "account_panel.h"
#include "../systems/account.h"
#include "ui.h"
#include "styles.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static char emailInput[128] = "";
static char passwordInput[65] = "";
static int focusField = 0; // sign in: 0 email, 1 password
static int accountTab = 0; // 0 friends, 1 requests, 2 messages, 3 blocked
static char chatInput[501] = "";
static char addFriendInput[129] = "";
static char blockInput[129] = "";
static int textFocus = 0; // 0 none, 1 chat, 2 add friend, 3 block
static std::string selectedFriendUid;

static std::string FitText(const std::string& text, int fontSize, int maxWidth);

static bool DrawInputField(Rectangle box, const char* text, bool active, bool secret)
{
    Vector2 mouse = GetMousePosition();
    bool hovered = CheckCollisionPointRec(mouse, box);
    DrawRectangleRounded(box, 0.25f, 8, active ? Color{ 245, 250, 255, 255 } : Color{ 214, 222, 238, 255 });
    DrawRectangleRoundedLinesEx(box, 0.25f, 8, active ? 2.5f : 1.5f, active ? Color{ 90, 170, 255, 255 } : Color{ 100, 115, 150, 255 });

    std::string shown = secret ? std::string(std::strlen(text), '*') : std::string(text);
    DrawText(FitText(shown, 24, (int)box.width - 26).c_str(), (int)box.x + 14, (int)box.y + 14, 24, Color{ 18, 22, 34, 255 });
    if (active && ((int)(GetTime() * 2.0) % 2 == 0))
    {
        int tw = MeasureText(shown.c_str(), 24);
        DrawText("|", (int)box.x + 14 + std::min(tw, (int)box.width - 28), (int)box.y + 14, 24, Color{ 18, 22, 34, 255 });
    }
    return hovered && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
}

static void TypeInto(char* buffer, int capacity)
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
    if (iso.size() < 16)
        return iso;
    std::string out = iso.substr(0, 16);
    out[10] = ' ';
    return out;
}

static bool DrawTab(Rectangle rect, const char* label, bool active)
{
    Color bg = active ? Color{ 74, 118, 196, 255 } : Color{ 36, 45, 72, 255 };
    DrawRectangleRounded(rect, 0.3f, 8, bg);
    DrawRectangleRoundedLinesEx(rect, 0.3f, 8, active ? 2.0f : 1.0f, active ? Color{ 150, 190, 255, 255 } : Color{ 64, 78, 116, 255 });
    int fs = 22;
    while (fs > 14 && MeasureText(label, fs) > (int)rect.width - 12) fs -= 1;
    DrawText(label, (int)(rect.x + rect.width / 2 - MeasureText(label, fs) / 2), (int)(rect.y + rect.height / 2 - fs / 2 - 1), fs, RAYWHITE);
    return CheckCollisionPointRec(GetMousePosition(), rect) && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
}

void DrawAccountPanel(Game& game, int screenWidth, int screenHeight)
{
    AccountView view = AccountGetView(game.account);

    const int panelW = 1360;
    const int panelH = 880;
    Rectangle panel = {
        (float)((screenWidth - panelW) / 2),
        (float)((screenHeight - panelH) / 2),
        (float)panelW,
        (float)panelH
    };

    DrawRectangle(0, 0, screenWidth, screenHeight, Color{ 6, 10, 22, 225 });
    DrawPanelBox(panel, Color{ 20, 26, 46, 252 }, Color{ 110, 136, 194, 255 }, 0.045f, 3.0f);

    DrawText("Panategwa Hub Account", (int)panel.x + 32, (int)panel.y + 22, 36, RAYWHITE);
    const char* hint = "Press Esc to close";
    DrawText(hint, (int)(panel.x + panelW - 32 - MeasureText(hint, 20)), (int)panel.y + 30, 20, Color{ 170, 185, 215, 255 });

    if (!view.signedIn)
    {
        DrawText("Sign in with the same email and password you use on panategwahub.",
            (int)panel.x + 32, (int)panel.y + 86, 22, Color{ 190, 200, 220, 255 });
        DrawText("This syncs your friends, friend requests and messages into the game.",
            (int)panel.x + 32, (int)panel.y + 116, 22, Color{ 190, 200, 220, 255 });

        int x = (int)panel.x + 220;
        int w = 560;

        DrawText("Email", x, (int)panel.y + 190, 22, RAYWHITE);
        Rectangle emailBox = { (float)x, (float)(panel.y + 220), (float)w, 54 };
        if (DrawInputField(emailBox, emailInput, focusField == 0, false))
            focusField = 0;

        DrawText("Password", x, (int)panel.y + 300, 22, RAYWHITE);
        Rectangle passwordBox = { (float)x, (float)(panel.y + 330), (float)w, 54 };
        if (DrawInputField(passwordBox, passwordInput, focusField == 1, true))
            focusField = 1;

        if (IsKeyPressed(KEY_TAB))
            focusField = 1 - focusField;
        TypeInto(focusField == 0 ? emailInput : passwordInput,
            focusField == 0 ? (int)sizeof(emailInput) : (int)sizeof(passwordInput));

        Rectangle signInBtn = { (float)x, (float)(panel.y + 418), 240, 56 };
        bool submit = DrawUiButton(signInBtn, "Sign In", view.busy ? Color{ 120, 124, 136, 255 } : Color{ 96, 200, 140, 255 });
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
            DrawText("Talking to Panategwa Hub...", x, (int)panel.y + 504, 24, Color{ 170, 185, 215, 255 });
        else if (!view.status.empty())
            DrawText(FitText(view.status, 24, panelW - 64).c_str(), x, (int)panel.y + 504, 24, Color{ 255, 160, 140, 255 });

        DrawText("No account yet, or forgot the password? Use the account page on the panategwahub website.",
            (int)panel.x + 32, (int)(panel.y + panelH - 50), 20, Color{ 150, 165, 195, 255 });
        textFocus = 0;
        return;
    }

    // ---- Signed in header ----
    std::string name = view.username.empty() ? std::string("Player") : view.username;
    DrawText(FitText("Signed in as " + name, 28, 700).c_str(), (int)panel.x + 32, (int)panel.y + 76, 28, RAYWHITE);
    DrawText(FitText(view.email, 18, 700).c_str(), (int)panel.x + 32, (int)panel.y + 112, 18, Color{ 170, 185, 215, 255 });
    if (view.verified)
        DrawText("Verified", (int)panel.x + 760, (int)panel.y + 82, 22, Color{ 140, 225, 140, 255 });
    else
        DrawText("Email not verified - verify it on panategwahub to use friends and messages.", (int)panel.x + 32, (int)panel.y + 140, 20, Color{ 255, 200, 120, 255 });

    Rectangle refreshBtn = { panel.x + panelW - 390, panel.y + 68, 150, 44 };
    Rectangle signOutBtn = { panel.x + panelW - 222, panel.y + 68, 190, 44 };
    if (view.busy)
        DrawText("Syncing...", (int)(refreshBtn.x - 112), (int)(refreshBtn.y + 10), 20, Color{ 170, 185, 215, 255 });
    if (DrawUiButton(refreshBtn, "Refresh", Color{ 170, 200, 240, 255 }) && !view.busy)
        AccountSync(game.account);
    if (DrawUiButton(signOutBtn, "Sign Out", Color{ 238, 168, 168, 255 }))
    {
        AccountSignOut(game.account);
        return;
    }

    if (!view.status.empty())
        DrawText(FitText(view.status, 21, panelW - 64).c_str(), (int)panel.x + 32, (int)panel.y + 166, 21, Color{ 255, 205, 140, 255 });

    int incomingCount = 0;
    for (const auto& m : view.messages)
        if (m.kind == "friend-request" && m.incoming && (m.status.empty() || m.status == "pending")) incomingCount++;
    int unreadCount = 0;
    for (const auto& m : view.messages)
        if (m.unread) unreadCount++;

    // ---- Tabs ----
    int tabX = (int)panel.x + 32;
    int tabY = (int)panel.y + 200;
    int tabW = 250;
    int tabH = 46;
    {
        char label[64];
        std::snprintf(label, sizeof(label), "Friends (%d)", (int)view.friends.size());
        if (DrawTab({ (float)tabX, (float)tabY, (float)tabW, (float)tabH }, label, accountTab == 0)) { accountTab = 0; textFocus = 0; }
        tabX += tabW + 12;
        std::snprintf(label, sizeof(label), "Requests (%d)", incomingCount);
        if (DrawTab({ (float)tabX, (float)tabY, (float)tabW, (float)tabH }, label, accountTab == 1)) { accountTab = 1; textFocus = 0; }
        tabX += tabW + 12;
        std::snprintf(label, sizeof(label), "Messages (%d)", unreadCount > 0 ? unreadCount : (int)view.messages.size());
        if (DrawTab({ (float)tabX, (float)tabY, (float)tabW, (float)tabH }, label, accountTab == 2)) { accountTab = 2; textFocus = 0; }
        tabX += tabW + 12;
        std::snprintf(label, sizeof(label), "Blocked (%d)", (int)view.blocked.size());
        if (DrawTab({ (float)tabX, (float)tabY, (float)tabW, (float)tabH }, label, accountTab == 3)) { accountTab = 3; textFocus = 0; }
    }

    const int contentX = (int)panel.x + 32;
    const int contentY = (int)panel.y + 268;
    const int contentW = panelW - 64;
    const int contentH = (int)(panel.y + panelH - 28) - contentY;

    if (!view.verified)
    {
        DrawText("Verify your email on panategwahub to load your friends and messages.",
            contentX + 10, contentY + 20, 24, Color{ 190, 200, 220, 255 });
        return;
    }

    auto runOp = [&](AccountOp op, const std::string& arg1 = "", const std::string& arg2 = "") {
        if (!view.busy)
            AccountRunOp(game.account, op, arg1, arg2);
    };

    if (accountTab == 0)
    {
        // ---- Friends + chat ----
        const int listW = 380;
        Rectangle listPanel = { (float)contentX, (float)contentY, (float)listW, (float)contentH };
        DrawRectangleRounded(listPanel, 0.04f, 8, Color{ 28, 35, 58, 255 });
        DrawRectangleRoundedLinesEx(listPanel, 0.04f, 8, 1.5f, Color{ 66, 82, 122, 255 });
        DrawText("Friends", contentX + 18, contentY + 14, 26, RAYWHITE);

        int rowY = contentY + 56;
        if (view.friends.empty())
            DrawText("No friends yet. Add one from the Requests tab.", contentX + 18, rowY, 20, Color{ 175, 190, 220, 255 });
        for (const auto& f : view.friends)
        {
            if (rowY + 46 > contentY + contentH - 10) break;
            Rectangle row = { (float)(contentX + 12), (float)rowY, (float)(listW - 24), 44.0f };
            bool chosen = (f.uid == selectedFriendUid);
            bool hovered = CheckCollisionPointRec(GetMousePosition(), row);
            DrawRectangleRounded(row, 0.3f, 8, chosen ? Color{ 72, 108, 178, 255 } : (hovered ? Color{ 48, 60, 94, 255 } : Color{ 38, 47, 76, 255 }));
            DrawText(FitText(f.username, 22, listW - 70).c_str(), (int)row.x + 14, (int)row.y + 10, 22, RAYWHITE);
            if (hovered && IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
            {
                selectedFriendUid = f.uid;
                chatInput[0] = '\0';
                textFocus = 1;
            }
            rowY += 50;
        }

        int chatX = contentX + listW + 20;
        int chatW = contentW - listW - 20;
        Rectangle chatPanel = { (float)chatX, (float)contentY, (float)chatW, (float)contentH };
        DrawRectangleRounded(chatPanel, 0.04f, 8, Color{ 28, 35, 58, 255 });
        DrawRectangleRoundedLinesEx(chatPanel, 0.04f, 8, 1.5f, Color{ 66, 82, 122, 255 });

        const AccountFriend* selected = nullptr;
        for (const auto& f : view.friends)
            if (f.uid == selectedFriendUid) { selected = &f; break; }
        if (!selected)
        {
            DrawText("Select a friend on the left to chat with them.", chatX + 24, contentY + 24, 22, Color{ 175, 190, 220, 255 });
            DrawText("Messages sent here appear on panategwahub too.", chatX + 24, contentY + 56, 20, Color{ 140, 155, 185, 255 });
            textFocus = 0;
        }
        else
        {
            DrawText(selected->username.c_str(), chatX + 22, contentY + 14, 28, RAYWHITE);
            Rectangle removeBtn = { (float)(chatX + chatW - 150), (float)(contentY + 12), 128.0f, 38.0f };
            if (DrawUiButton(removeBtn, "Remove", Color{ 236, 170, 170, 255 }))
            {
                std::string uid = selected->uid;
                selectedFriendUid.clear();
                runOp(AccountOp::RemoveFriend, uid);
                return;
            }

            std::vector<const AccountMessage*> convo;
            for (const auto& m : view.messages)
            {
                if (m.kind != "direct-message") continue;
                if ((m.fromUid == view.uid && m.toUid == selected->uid) || (m.fromUid == selected->uid && m.toUid == view.uid))
                    convo.push_back(&m);
            }
            // view.messages is newest first. Draw oldest of the last 10 at the top.
            int maxShown = 10;
            int start = (int)convo.size() - maxShown;
            if (start < 0) start = 0;
            int areaTop = contentY + 64;
            int inputH = 84;
            int areaBottom = contentY + contentH - inputH;
            int lineY = areaTop;
            int available = areaBottom - areaTop;
            int lineH = 46;
            (void)available;
            int count = (int)convo.size() - start;
            lineY = areaBottom - count * lineH - 6;
            if (lineY < areaTop) lineY = areaTop;
            if (convo.empty())
                DrawText("No messages with this friend yet. Say hello!", chatX + 22, areaTop + 6, 20, Color{ 175, 190, 220, 255 });
            for (int i = start; i < (int)convo.size(); i++)
            {
                const AccountMessage& m = *convo[i];
                bool mine = (m.fromUid == view.uid);
                std::string body = m.body;
                int bw = MeasureText(body.c_str(), 20);
                int boxW = std::min(bw + 30, chatW - 150);
                float bx = mine ? (float)(chatX + chatW - 22 - boxW) : (float)(chatX + 22);
                Rectangle bubble = { bx, (float)lineY, (float)boxW, 38.0f };
                DrawRectangleRounded(bubble, 0.4f, 8, mine ? Color{ 66, 110, 186, 255 } : Color{ 52, 62, 94, 255 });
                DrawText(FitText(body, 20, boxW - 24).c_str(), (int)bx + 12, lineY + 8, 20, RAYWHITE);
                if (!mine && m.unread && CheckCollisionPointRec(GetMousePosition(), bubble) && IsMouseButtonPressed(MOUSE_BUTTON_RIGHT))
                    runOp(AccountOp::MarkRead, m.id);
                lineY += lineH;
            }

            // Input row
            Rectangle inputBox = { (float)(chatX + 22), (float)(contentY + contentH - 64), (float)(chatW - 190), 46.0f };
            if (DrawInputField(inputBox, chatInput, textFocus == 1, false))
                textFocus = 1;
            Rectangle sendBtn = { (float)(chatX + chatW - 156), (float)(contentY + contentH - 64), 134.0f, 46.0f };
            bool send = DrawUiButton(sendBtn, "Send", Color{ 96, 200, 140, 255 });
            if (textFocus == 1)
            {
                TypeInto(chatInput, (int)sizeof(chatInput));
                if (IsKeyPressed(KEY_ENTER))
                    send = true;
            }
            if (send)
            {
                if (chatInput[0] != '\0' && !view.busy)
                {
                    runOp(AccountOp::SendMessage, selected->uid, chatInput);
                    chatInput[0] = '\0';
                }
            }
        }
    }
    else if (accountTab == 1)
    {
        // ---- Requests ----
        DrawText("Friend requests", contentX + 8, contentY, 28, RAYWHITE);
        int rowY = contentY + 48;
        bool anyIncoming = false;
        for (const auto& m : view.messages)
        {
            if (m.kind != "friend-request" || !m.incoming || !(m.status.empty() || m.status == "pending"))
                continue;
            anyIncoming = true;
            Rectangle row = { (float)(contentX + 8), (float)rowY, (float)(contentW - 16), 66.0f };
            DrawRectangleRounded(row, 0.22f, 8, Color{ 36, 46, 76, 255 });
            DrawText(FitText(m.fromName, 24, 360).c_str(), (int)row.x + 18, (int)row.y + 8, 24, RAYWHITE);
            DrawText(FitText(m.body, 19, 700).c_str(), (int)row.x + 18, (int)row.y + 38, 19, Color{ 185, 200, 230, 255 });
            Rectangle acceptBtn = { row.x + row.width - 430, row.y + 12, 128.0f, 42.0f };
            Rectangle declineBtn = { row.x + row.width - 292, row.y + 12, 128.0f, 42.0f };
            Rectangle blockBtn = { row.x + row.width - 154, row.y + 12, 128.0f, 42.0f };
            std::string id = m.id;
            if (DrawUiButton(acceptBtn, "Accept", Color{ 96, 200, 140, 255 })) { runOp(AccountOp::AcceptRequest, id); return; }
            if (DrawUiButton(declineBtn, "Decline", Color{ 240, 210, 140, 255 })) { runOp(AccountOp::DeclineRequest, id); return; }
            if (DrawUiButton(blockBtn, "Block", Color{ 236, 160, 160, 255 })) { runOp(AccountOp::Block, m.fromUid); return; }
            rowY += 74;
        }
        if (!anyIncoming)
        {
            DrawText("No new friend requests.", contentX + 12, rowY, 22, Color{ 175, 190, 220, 255 });
            rowY += 38;
        }

        rowY += 20;
        DrawText("Sent requests", contentX + 8, rowY, 26, RAYWHITE);
        rowY += 40;
        bool anyOutgoing = false;
        for (const auto& m : view.messages)
        {
            if (m.kind != "friend-request" || m.incoming || !(m.status.empty() || m.status == "pending"))
                continue;
            anyOutgoing = true;
            DrawText(("Waiting for " + m.toName).c_str(), contentX + 18, rowY, 22, Color{ 205, 215, 235, 255 });
            rowY += 32;
            if (rowY > contentY + contentH - 150) break;
        }
        if (!anyOutgoing)
        {
            DrawText("No sent requests waiting.", contentX + 18, rowY, 20, Color{ 160, 175, 205, 255 });
            rowY += 34;
        }

        // Add friend by player ID
        int addY = contentY + contentH - 92;
        DrawText("Add friend by player ID", contentX + 8, addY, 24, RAYWHITE);
        Rectangle idBox = { (float)(contentX + 8), (float)(addY + 36), 640.0f, 46.0f };
        if (DrawInputField(idBox, addFriendInput, textFocus == 2, false))
            textFocus = 2;
        Rectangle addBtn = { (float)(contentX + 662), (float)(addY + 36), 220.0f, 46.0f };
        bool add = DrawUiButton(addBtn, "Send Request", Color{ 108, 168, 245, 255 });
        if (textFocus == 2)
        {
            TypeInto(addFriendInput, (int)sizeof(addFriendInput));
            if (IsKeyPressed(KEY_ENTER)) add = true;
        }
        if (add && addFriendInput[0] != '\0' && !view.busy)
        {
            runOp(AccountOp::SendFriendRequest, addFriendInput);
            addFriendInput[0] = '\0';
        }
    }
    else if (accountTab == 2)
    {
        // ---- Messages ----
        DrawText("Messages", contentX + 8, contentY, 28, RAYWHITE);
        int rowY = contentY + 46;
        bool any = false;
        for (const auto& m : view.messages)
        {
            if (m.kind == "friend-request") continue;
            if (rowY + 62 > contentY + contentH) break;
            any = true;
            Rectangle row = { (float)(contentX + 8), (float)rowY, (float)(contentW - 16), 58.0f };
            DrawRectangleRounded(row, 0.22f, 8, m.unread ? Color{ 46, 62, 106, 255 } : Color{ 36, 46, 76, 255 });
            std::string label = m.kind == "direct-message" ? (m.incoming ? m.fromName : ("To " + m.toName)) : (m.title.empty() ? m.kind : m.title);
            if (m.unread) label = "* " + label;
            DrawText(FitText(label, 21, 320).c_str(), (int)row.x + 16, (int)row.y + 7, 21, m.unread ? Color{ 255, 225, 140, 255 } : Color{ 205, 215, 235, 255 });
            DrawText(ShortTime(m.createdAt).c_str(), (int)(row.x + row.width - 170), (int)row.y + 9, 16, Color{ 130, 145, 175, 255 });
            DrawText(FitText(m.body, 20, (int)row.width - 420).c_str(), (int)row.x + 16, (int)row.y + 31, 20, RAYWHITE);
            if (m.kind == "direct-message" && m.incoming && m.unread)
            {
                Rectangle readBtn = { row.x + row.width - 128, row.y + 11, 112.0f, 36.0f };
                if (DrawUiButton(readBtn, "Mark read", Color{ 170, 205, 245, 255 }))
                {
                    runOp(AccountOp::MarkRead, m.id);
                    return;
                }
            }
            rowY += 66;
        }
        if (!any)
            DrawText("No messages yet. Open the Friends tab and send one.", contentX + 12, rowY + 6, 22, Color{ 175, 190, 220, 255 });
        textFocus = 0;
    }
    else
    {
        // ---- Blocked ----
        DrawText("Blocked players", contentX + 8, contentY, 28, RAYWHITE);
        int rowY = contentY + 48;
        if (view.blocked.empty())
            DrawText("You have not blocked anyone.", contentX + 18, rowY, 22, Color{ 175, 190, 220, 255 });
        for (const auto& b : view.blocked)
        {
            Rectangle row = { (float)(contentX + 8), (float)rowY, (float)(contentW - 16), 56.0f };
            DrawRectangleRounded(row, 0.22f, 8, Color{ 44, 36, 52, 255 });
            DrawText(FitText(b.username, 23, 600).c_str(), (int)row.x + 16, (int)row.y + 14, 23, RAYWHITE);
            Rectangle unblockBtn = { row.x + row.width - 160, row.y + 9, 140.0f, 38.0f };
            std::string uid = b.uid;
            if (DrawUiButton(unblockBtn, "Unblock", Color{ 160, 205, 245, 255 })) { runOp(AccountOp::Unblock, uid); return; }
            rowY += 64;
            if (rowY > contentY + contentH - 130) break;
        }

        int blockY = contentY + contentH - 92;
        DrawText("Block a player by ID", contentX + 8, blockY, 24, RAYWHITE);
        Rectangle idBox = { (float)(contentX + 8), (float)(blockY + 36), 640.0f, 46.0f };
        if (DrawInputField(idBox, blockInput, textFocus == 3, false))
            textFocus = 3;
        Rectangle blockBtn = { (float)(contentX + 662), (float)(blockY + 36), 200.0f, 46.0f };
        bool block = DrawUiButton(blockBtn, "Block", Color{ 236, 160, 160, 255 });
        if (textFocus == 3)
        {
            TypeInto(blockInput, (int)sizeof(blockInput));
            if (IsKeyPressed(KEY_ENTER)) block = true;
        }
        if (block && blockInput[0] != '\0' && !view.busy)
        {
            runOp(AccountOp::Block, blockInput);
            blockInput[0] = '\0';
        }
    }
}
