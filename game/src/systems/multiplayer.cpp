#include "multiplayer.h"
#include "multiplayer.h"
#include "net.h"
#include "account.h"
#include "terrain.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

static NetSession g_session;
static std::string g_status;
static std::string g_selfUid;
static std::string g_selfName;
static std::string g_hostUid;
static std::string g_hostName;
static float g_sendTimer = 0.0f;
static float g_lobbyTimer = 0.0f;
static float g_worldTextTimer = 0.0f;
static float g_saveTimer = 0.0f;

static std::string Fmt(float value)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.3f", value);
    return buf;
}

static void AddChat(Game& game, const std::string& name, const std::string& text, bool mine, float seconds = 9.0f)
{
    ChatEntry entry;
    entry.name = name;
    entry.text = text;
    entry.mine = mine;
    entry.timer = seconds;
    game.chatLog.push_back(entry);
    if (game.chatLog.size() > 8)
        game.chatLog.erase(game.chatLog.begin());
}

const std::string& MultiplayerGetStatus()
{
    return g_status;
}

int MultiplayerPort()
{
    return 47777;
}

static NetPolicy CurrentPolicy(const Game& game)
{
    NetPolicy policy;
    policy.whitelistOnly = game.mpWhitelistOnly;
    policy.hostUid = g_selfUid;
    policy.whitelist = game.mpWhitelist;
    policy.banned = game.mpBanned;
    return policy;
}

bool MultiplayerHostWorld(Game& game, const std::string& worldName, std::string& error)
{
    std::string token, uid, username;
    bool verified = false;
    if (!AccountGetSession(game.account, token, uid, username, verified))
    {
        error = "Sign in to your Panategwa Hub account to host a world.";
        return false;
    }
    if (!verified)
    {
        error = "Verify your email on panategwahub to host a world.";
        return false;
    }
    if (!LoadWorld(game, worldName))
    {
        error = "Could not load that world.";
        return false;
    }

    g_selfUid = uid;
    g_selfName = username.empty() ? std::string("Player") : username;
    g_hostUid = g_selfUid;
    g_hostName = g_selfName;
    game.hostingWorld = true;
    game.mpConnected = true;
    game.mpWorldName = worldName;
    game.mpPanelOpen = false;
    game.remotePlayers.clear();
    game.chatLog.clear();
    g_sendTimer = 0.0f;
    g_lobbyTimer = 0.0f;
    g_worldTextTimer = 0.0f;
    g_saveTimer = 0.0f;

    if (!g_session.StartHost(MultiplayerPort(), uid, g_selfName, SaveWorldToText(game), CurrentPolicy(game)))
    {
        game.hostingWorld = false;
        game.mpConnected = false;
        error = "Could not start hosting.";
        return false;
    }
    g_status = "Hosting \"" + worldName + "\" on port " + std::to_string(MultiplayerPort()) + ".";
    AddChat(game, "", "World is open on port " + std::to_string(MultiplayerPort()) + ". Friends can join from Multiplayer.", false, 12.0f);
    game.state = GameState::Playing;
    return true;
}

bool MultiplayerJoin(Game& game, const std::string& ip, int port, std::string& error)
{
    std::string token, uid, username;
    bool verified = false;
    if (!AccountGetSession(game.account, token, uid, username, verified))
    {
        error = "Sign in to your Panategwa Hub account to play multiplayer.";
        return false;
    }
    if (!verified)
    {
        error = "Verify your email on panategwahub to play multiplayer.";
        return false;
    }
    if (ip.empty() || port <= 0 || port > 65535)
    {
        error = "Enter a valid host address and port.";
        return false;
    }

    g_selfName = username.empty() ? std::string("Player") : username;
    g_hostUid.clear();
    g_hostName.clear();
    game.hostingWorld = false;
    game.mpConnected = false; // true after WELCOME
    game.mpWorldName = "Connecting...";
    g_sendTimer = 0.0f;
    g_status = "Connecting to " + ip + ":" + std::to_string(port) + "...";
    if (!g_session.StartJoin(ip, port, token, g_selfName))
    {
        error = "Could not start the connection.";
        return false;
    }
    return true;
}

void MultiplayerLeave(Game& game)
{
    if (game.hostingWorld)
    {
        if (!game.mpWorldName.empty())
            SaveWorld(game, game.mpWorldName);
        AccountDeleteLobby(game.account);
    }
    g_session.Stop();
    game.hostingWorld = false;
    game.mpConnected = false;
    game.mpPanelOpen = false;
    game.remotePlayers.clear();
    g_hostUid.clear();
    g_hostName.clear();
    g_worldTextTimer = 0.0f;
    g_saveTimer = 0.0f;
    g_status.clear();
}

void MultiplayerSendChat(Game& game, const std::string& text)
{
    std::string trimmed = text;
    size_t a = trimmed.find_first_not_of(" \t\r\n");
    if (a == std::string::npos)
        return;
    size_t b = trimmed.find_last_not_of(" \t\r\n");
    trimmed = trimmed.substr(a, b - a + 1);
    if (trimmed.empty() || trimmed.size() > 160)
        return;
    if (game.mpConnected)
    {
        AddChat(game, g_selfName, trimmed, true);
        if (game.hostingWorld)
            g_session.Send("CHAT|" + NetEncode(g_selfUid) + "|" + NetEncode(g_selfName) + "|" + NetEncode(trimmed));
        else
            g_session.Send("CHAT|" + NetEncode(trimmed));
    }
}

void MultiplayerKick(Game& game, const std::string& uid, bool ban)
{
    if (!game.hostingWorld || uid.empty())
        return;
    std::string name = "Player";
    for (const auto& remote : game.remotePlayers)
        if (remote.uid == uid) { name = remote.name; break; }
    if (ban)
    {
        if (std::find(game.mpBanned.begin(), game.mpBanned.end(), uid) == game.mpBanned.end())
            game.mpBanned.push_back(uid);
        game.mpWhitelist.erase(std::remove(game.mpWhitelist.begin(), game.mpWhitelist.end(), uid), game.mpWhitelist.end());
        g_session.Kick(uid, "You are banned from this world.");
        AddChat(game, "", name + " was banned.", false, 8.0f);
    }
    else
    {
        g_session.Kick(uid, "You were kicked from the world.");
        AddChat(game, "", name + " was kicked.", false, 8.0f);
    }
}

void MultiplayerLocalEvent(Game& game, const std::string& payload)
{
    if (!game.mpConnected)
        return;
    if (game.hostingWorld)
        g_session.Send("EV|" + NetEncode(g_selfUid) + "|" + payload);
    else
        g_session.Send("REQ|" + payload);
}

static bool ApplyEvent(Game& game, const std::string& payload)
{
    std::vector<std::string> f = NetSplit(payload);
    if (f.empty())
        return false;

    if (f[0] == "PLACE" && f.size() >= 5)
    {
        int type = std::atoi(f[1].c_str());
        float x = (float)std::atof(f[2].c_str());
        float y = (float)std::atof(f[3].c_str());
        float z = (float)std::atof(f[4].c_str());
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
            return false;
        if (std::fabs(x) > Terrain::Limit || std::fabs(z) > Terrain::Limit || y < -20.0f || y > 200.0f)
            return false;
        if (type == 6)
        {
            for (const auto& box : game.boulders)
            {
                if (std::fabs(box.center.x - x) < 0.6f && std::fabs(box.center.y - y) < 0.6f &&
                    std::fabs(box.center.z - z) < 0.6f)
                    return false;
            }
            BoxCollider block;
            block.center = { x, y, z };
            block.halfSize = { 0.5f, 0.5f, 0.5f };
            block.placed = true;
            game.boulders.push_back(block);
            return true;
        }
        if (type == 4)
        {
            Item fire;
            fire.type = ItemType::Campfire;
            fire.position = { x, y, z };
            fire.velocity = { 0, 0, 0 };
            fire.mass = 1.0f;
            fire.onGround = true;
            game.campfires.push_back(fire);
            return true;
        }
        return false;
    }

    if (f[0] == "BREAK" && f.size() >= 4)
    {
        float x = (float)std::atof(f[1].c_str());
        float y = (float)std::atof(f[2].c_str());
        float z = (float)std::atof(f[3].c_str());
        for (size_t i = 0; i < game.boulders.size(); i++)
        {
            const BoxCollider& box = game.boulders[i];
            if (std::fabs(box.center.x - x) < 0.25f && std::fabs(box.center.y - y) < 0.25f &&
                std::fabs(box.center.z - z) < 0.25f)
            {
                if (box.tree)
                    game.removedTrees.push_back(box.center);
                game.boulders.erase(game.boulders.begin() + i);
                return true;
            }
        }
        return false;
    }

    if (f[0] == "PICK" && f.size() >= 5)
    {
        int kind = std::atoi(f[1].c_str());
        float x = (float)std::atof(f[2].c_str());
        float y = (float)std::atof(f[3].c_str());
        float z = (float)std::atof(f[4].c_str());
        std::vector<Item>* items = (kind == 1) ? &game.rocks : (kind == 2) ? &game.sticks : (kind == 3) ? &game.plants : nullptr;
        if (!items)
            return false;
        int best = -1;
        float bestDist = 2.5f * 2.5f;
        for (size_t i = 0; i < items->size(); i++)
        {
            const Item& item = (*items)[i];
            float dx = item.position.x - x, dy = item.position.y - y, dz = item.position.z - z;
            float d = dx * dx + dy * dy + dz * dz;
            if (d < bestDist) { bestDist = d; best = (int)i; }
        }
        if (best < 0)
            return false;
        items->erase(items->begin() + best);
        return true;
    }

    if (f[0] == "DROP" && f.size() >= 5)
    {
        int kind = std::atoi(f[1].c_str());
        if (kind < 1 || kind > 3)
            return false;
        float x = (float)std::atof(f[2].c_str());
        float y = (float)std::atof(f[3].c_str());
        float z = (float)std::atof(f[4].c_str());
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
            return false;
        Item item;
        item.type = (kind == 1) ? ItemType::Rock : (kind == 2) ? ItemType::Stick : ItemType::Plant;
        item.position = { x, y, z };
        item.velocity = { 0, 0, 0 };
        item.mass = (kind == 1) ? 2.0f : (kind == 3 ? 1.0f : 0.5f);
        item.onGround = false;
        if (kind == 1) game.rocks.push_back(item);
        else if (kind == 2) game.sticks.push_back(item);
        else game.plants.push_back(item);
        return true;
    }
    return false;
}

void MultiplayerUpdate(Game& game, float dt)
{
    std::string newStatus = g_session.TakeStatus();
    if (!newStatus.empty())
        g_status = newStatus;

    std::vector<std::string> lines = g_session.TakeInbox();
    for (const std::string& line : lines)
    {
        std::vector<std::string> f = NetSplit(line);
        if (f.empty())
            continue;
        const std::string& tag = f[0];

        if (tag == "WELCOME" && f.size() >= 5)
        {
            std::string worldText = NetDecode(f[4]);
            g_selfUid = NetDecode(f[1]);
            g_hostUid = NetDecode(f[2]);
            g_hostName = NetDecode(f[3]);
            LoadWorldFromText(game, worldText, "Multiplayer");
            game.player.position.x += 1.5f;
            game.player.position.y += 1.2f;
            game.player.velocity = { 0, 0, 0 };
            game.currentWorldName.clear();
            game.hostingWorld = false;
            game.mpConnected = true;
            game.mpWorldName = g_hostName + "'s world";
            game.remotePlayers.clear();
            game.chatLog.clear();
            game.state = GameState::Playing;
            g_status.clear();
            AddChat(game, "", "Joined " + g_hostName + "'s world.", false, 10.0f);
        }
        else if (tag == "DENIED" && f.size() >= 2)
        {
            g_status = NetDecode(f[1]);
            g_session.Stop();
            game.mpConnected = false;
            game.hostingWorld = false;
        }
        else if (tag == "KICK" && f.size() >= 2)
        {
            std::string reason = NetDecode(f[1]);
            bool wasInWorld = game.mpConnected && !game.hostingWorld;
            g_session.Stop();
            game.mpConnected = false;
            game.hostingWorld = false;
            game.remotePlayers.clear();
            if (wasInWorld)
            {
                g_status = "You left the world: " + reason;
                ResetWorld(game);
                game.state = GameState::Multiplayer;
            }
            else
            {
                g_status = reason;
            }
        }
        else if (tag == "NET" && f.size() >= 2)
        {
            std::string reason = NetDecode(f[1]);
            if (game.mpConnected || game.hostingWorld)
                g_status = reason;
            g_session.Stop();
            bool wasInWorld = game.mpConnected && !game.hostingWorld;
            game.mpConnected = false;
            game.hostingWorld = false;
            game.remotePlayers.clear();
            if (wasInWorld)
            {
                ResetWorld(game);
                game.state = GameState::Multiplayer;
            }
        }
        else if (tag == "P" && f.size() >= 8)
        {
            std::string uid = NetDecode(f[1]);
            if (uid.empty() || uid == g_selfUid)
                continue;
            std::string name = NetDecode(f[2]);
            RemotePlayer* target = nullptr;
            for (auto& remote : game.remotePlayers)
                if (remote.uid == uid) { target = &remote; break; }
            if (!target)
            {
                game.remotePlayers.push_back(RemotePlayer());
                target = &game.remotePlayers.back();
                target->uid = uid;
            }
            target->name = name;
            target->position.x = (float)std::atof(f[3].c_str());
            target->position.y = (float)std::atof(f[4].c_str());
            target->position.z = (float)std::atof(f[5].c_str());
            target->yaw = (float)std::atof(f[6].c_str());
            target->pitch = (float)std::atof(f[7].c_str());
        }
        else if (tag == "LEAVE" && f.size() >= 2)
        {
            std::string uid = NetDecode(f[1]);
            for (size_t i = 0; i < game.remotePlayers.size(); i++)
            {
                if (game.remotePlayers[i].uid == uid)
                {
                    if (game.state == GameState::Playing)
                        AddChat(game, "", game.remotePlayers[i].name + " left the world.", false, 6.0f);
                    game.remotePlayers.erase(game.remotePlayers.begin() + i);
                    break;
                }
            }
        }
        else if (tag == "JOIN" && f.size() >= 3)
        {
            if (game.state == GameState::Playing)
                AddChat(game, "", NetDecode(f[2]) + " joined the world.", false, 6.0f);
        }
        else if (tag == "CHAT" && f.size() >= 4)
        {
            std::string uid = NetDecode(f[1]);
            if (uid == g_selfUid)
                continue;
            AddChat(game, NetDecode(f[2]), NetDecode(f[3]), false);
        }
        else if (tag == "REQ" && f.size() >= 3 && game.hostingWorld)
        {
            std::string uid = NetDecode(f[1]);
            std::string payload = line.substr(line.find('|', line.find('|') + 1) + 1);
            if (ApplyEvent(game, payload))
                g_session.Send("EV|" + NetEncode(uid) + "|" + payload);
        }
        else if (tag == "EV" && f.size() >= 3)
        {
            std::string uid = NetDecode(f[1]);
            if (uid == g_selfUid)
                continue;
            std::string payload = line.substr(line.find('|', line.find('|') + 1) + 1);
            ApplyEvent(game, payload);
        }
    }

    for (size_t i = 0; i < game.chatLog.size();)
    {
        game.chatLog[i].timer -= dt;
        if (game.chatLog[i].timer <= 0.0f)
            game.chatLog.erase(game.chatLog.begin() + i);
        else
            i++;
    }

    if (game.hostingWorld)
    {
        if (!g_session.IsActive())
        {
            // The host socket could not start or stopped.
            if (g_status.empty())
                g_status = "Hosting stopped.";
            game.hostingWorld = false;
            game.mpConnected = false;
            game.remotePlayers.clear();
            ResetWorld(game);
            game.state = GameState::Multiplayer;
            return;
        }
        g_session.SetPolicy(CurrentPolicy(game));
        g_worldTextTimer += dt;
        if (g_worldTextTimer >= 0.5f)
        {
            g_worldTextTimer = 0.0f;
            g_session.SetHostWorldText(SaveWorldToText(game));
        }
        g_lobbyTimer += dt;
        if (g_lobbyTimer >= 8.0f)
        {
            g_lobbyTimer = 0.0f;
            AccountLobby lobby;
            lobby.ownerUid = g_selfUid;
            lobby.ownerName = g_selfName;
            lobby.worldName = game.mpWorldName;
            lobby.port = MultiplayerPort();
            lobby.whitelistOnly = game.mpWhitelistOnly;
            lobby.players = 1 + (int)game.remotePlayers.size();
            AccountPublishLobby(game.account, lobby);
        }
        g_saveTimer += dt;
        if (g_saveTimer >= 15.0f)
        {
            g_saveTimer = 0.0f;
            SaveWorld(game, game.mpWorldName);
        }
    }

    g_sendTimer += dt;
    if (g_sendTimer >= 0.066f)
    {
        g_sendTimer = 0.0f;
        if (game.mpConnected)
        {
            Player& p = game.player;
            std::string state = Fmt(p.position.x) + "|" + Fmt(p.position.y) + "|" + Fmt(p.position.z) + "|" +
                Fmt(p.yaw) + "|" + Fmt(p.pitch);
            if (game.hostingWorld)
                g_session.Send("P|" + NetEncode(g_selfUid) + "|" + NetEncode(g_selfName) + "|" + state);
            else
                g_session.Send("P|" + state);
        }
    }
}
