#include "multiplayer.h"
#include "net.h"
#include "account.h"
#include "terrain.h"
#include "inventory.h"
#include "crafting.h"
#include "audio.h"
#include "settings.h"
#include "../ui/styles.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>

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
static int g_activeHostPort = 0; // port the running host server is bound to

// Local test mode (--dev-* flags).
static bool g_devLocal = false;
static std::string g_devName;

// Reconnect state after the host hands the world to another player.
static bool g_redirecting = false;
static std::string g_redirectUid;
static std::string g_redirectName;
static std::string g_redirectIp;
static int g_redirectPort = 0;
static float g_redirectTimer = 0.0f;
static int g_redirectDirectLeft = 0;
static float g_redirectLobbyClock = 0.0f;
static bool g_redirectLobbyRefresh = false;

static void MpLog(const char* format, ...)
{
    char buffer[600];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    TraceLog(LOG_INFO, "MP: %s", buffer);
}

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
    // While hosting, keep the port the server was opened on (a Settings change
    // during hosting must not make the lobby advertise a different port).
    return g_activeHostPort > 0 ? g_activeHostPort : GetSettings().hostPort;
}

bool MultiplayerIsRedirecting()
{
    return g_redirecting;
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

static bool GetSession(Game& game, std::string& token, std::string& uid, std::string& name, bool& verified)
{
    if (g_devLocal)
    {
        token = "localdev";
        name = g_devName.empty() ? std::string("Tester") : g_devName;
        uid = "dev-" + name;
        verified = true;
        return true;
    }
    return AccountGetSession(game.account, token, uid, name, verified);
}

static std::string SanitizeWorldName(const std::string& name)
{
    std::string out;
    for (char c : name)
    {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_')
            out += c;
    }
    while (!out.empty() && out.back() == ' ')
        out.pop_back();
    if (out.size() > 16)
        out = out.substr(0, 16);
    if (out.empty())
        out = "Shared";
    return out;
}

// Name used to save a world this player received from a host. It never
// overwrites one of this player's own worlds.
static std::string MakeLocalSharedName(const std::string& wanted)
{
    std::string base = SanitizeWorldName(wanted);
    if (!WorldExists(base))
        return base;
    for (int i = 2; i < 100; i++)
    {
        std::string suffix = "-" + std::to_string(i);
        std::string candidate = base.substr(0, 16 - suffix.size()) + suffix;
        if (!WorldExists(candidate))
            return candidate;
    }
    return base;
}

static bool StartHosting(Game& game, const std::string& localWorldName)
{
    int port = GetSettings().hostPort;
    g_hostUid = g_selfUid;
    g_hostName = g_selfName;
    game.hostingWorld = true;
    game.mpConnected = true;
    game.mpWorldName = localWorldName;
    game.mpPanelOpen = false;
    game.mpKeepOpen = GetSettings().keepOpenAfterLeave;
    g_sendTimer = 0.0f;
    g_lobbyTimer = 8.0f; // publish the open world now
    g_worldTextTimer = 0.0f;
    g_saveTimer = 0.0f;

    if (!g_session.StartHost(port, g_selfUid, g_selfName, SaveWorldToText(game), CurrentPolicy(game)))
        return false;
    g_activeHostPort = port;

    MpLog("hosting \"%s\" as %s (%s) on port %d, keepOpen=%d", localWorldName.c_str(), g_selfName.c_str(), g_selfUid.c_str(), port, game.mpKeepOpen ? 1 : 0);
    return true;
}

static void PublishLobby(Game& game)
{
    if (g_devLocal)
        return;
    AccountLobby lobby;
    lobby.ownerUid = g_selfUid;
    lobby.ownerName = g_selfName;
    lobby.worldName = game.mpWorldName;
    lobby.port = MultiplayerPort();
    lobby.whitelistOnly = game.mpWhitelistOnly;
    lobby.players = 1 + (int)game.remotePlayers.size();
    AccountPublishLobby(game.account, lobby);
}

bool MultiplayerHostWorld(Game& game, const std::string& worldName, std::string& error)
{
    std::string token, uid, username;
    bool verified = false;
    if (!GetSession(game, token, uid, username, verified))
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
    bool oldWorldVersion = IsOldWorldVersion(game.worldGameVersion);
    std::string oldWorldLabel = WorldVersionLabel(game.worldGameVersion);

    g_selfUid = uid;
    g_selfName = username.empty() ? std::string("Player") : username;
    g_redirecting = false;
    game.remotePlayers.clear();
    game.chatLog.clear();

    std::string oldName = game.mpWorldName;
    (void)oldName;
    if (!StartHosting(game, worldName))
    {
        game.hostingWorld = false;
        game.mpConnected = false;
        error = "Could not start hosting. Is port " + std::to_string(MultiplayerPort()) + " in use?";
        return false;
    }
    g_status = "Hosting \"" + worldName + "\" on port " + std::to_string(MultiplayerPort()) + ".";
    AddChat(game, "", "World is open on port " + std::to_string(MultiplayerPort()) + ". Friends can join from Multiplayer.", false, 12.0f);
    if (oldWorldVersion)
    {
        AddChat(game, "", "Warning: this world was saved with " + oldWorldLabel + ". You are running " + Styles::game_version + ".", false, 15.0f);
        ShowGameMessage(game, "Warning: this is an old-version world.");
    }
    game.state = GameState::Playing;
    return true;
}

bool MultiplayerJoin(Game& game, const std::string& ip, int port, std::string& error)
{
    std::string token, uid, username;
    bool verified = false;
    if (!GetSession(game, token, uid, username, verified))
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
    g_redirecting = false;
    game.hostingWorld = false;
    game.mpConnected = false; // true after WELCOME
    game.mpWorldName = "Connecting...";
    g_sendTimer = 0.0f;
    g_status = "Connecting to " + ip + ":" + std::to_string(port) + "...";
    MpLog("joining %s:%d as %s", ip.c_str(), port, g_selfName.c_str());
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
        if (!g_devLocal)
            AccountDeleteLobby(game.account);

        // Keep the world open for the other players: hand the host role over.
        if (game.mpKeepOpen && !game.remotePlayers.empty())
        {
            std::string nextUid = game.remotePlayers.front().uid;
            std::string nextName = game.remotePlayers.front().name;
            g_session.Handoff(nextUid, game.mpWorldName, SaveWorldToText(game));
            MpLog("leaving: handing the world to %s (%s)", nextName.c_str(), nextUid.c_str());
        }
        else
        {
            MpLog("leaving: closing the hosted world (%s)", game.mpKeepOpen ? "nobody else here" : "handoff is off");
        }
    }
    g_session.Stop();
    g_activeHostPort = 0;
    game.hostingWorld = false;
    game.mpConnected = false;
    game.mpPanelOpen = false;
    game.remotePlayers.clear();
    g_hostUid.clear();
    g_hostName.clear();
    g_worldTextTimer = 0.0f;
    g_saveTimer = 0.0f;
    g_lobbyTimer = 0.0f;
    g_redirecting = false;
    g_redirectUid.clear();
    g_redirectName.clear();
    g_redirectIp.clear();
    g_redirectPort = 0;
    g_redirectTimer = 0.0f;
    g_status.clear();
}

void MultiplayerMakeHost(Game& game, const std::string& newHostUid)
{
    if (!game.hostingWorld || newHostUid.empty())
        return;
    std::string name = "Player";
    for (const auto& remote : game.remotePlayers)
        if (remote.uid == newHostUid) { name = remote.name; break; }

    MpLog("make host: handing the world to %s (%s)", name.c_str(), newHostUid.c_str());
    g_session.Handoff(newHostUid, game.mpWorldName, SaveWorldToText(game));
    if (!g_devLocal)
        AccountDeleteLobby(game.account);
    SaveWorld(game, game.mpWorldName);

    game.hostingWorld = false;
    game.mpConnected = false;
    game.mpPanelOpen = false;
    g_hostUid.clear();
    g_hostName.clear();
    g_lobbyTimer = 0.0f;

    // This player stays in the world and reconnects to the new host. The new
    // host publishes its address in the Open worlds list, so look there.
    g_redirecting = true;
    g_redirectUid = newHostUid;
    g_redirectName = name;
    g_redirectIp.clear();
    g_redirectPort = 0;
    g_redirectDirectLeft = 0;
    g_redirectLobbyClock = 0.0f;
    g_redirectTimer = 1.5f;
    g_redirectLobbyRefresh = true;
    g_session.Stop();
    g_status = "Handing the world to " + name + "...";
    AddChat(game, "", "You handed the world to " + name + ". Reconnecting as a player...", false, 10.0f);
}

static void BeginRedirect(Game& game, const std::string& uid, const std::string& name, const std::string& ip, int port)
{
    g_redirecting = true;
    g_redirectUid = uid;
    g_redirectName = name;
    g_redirectIp = ip;
    g_redirectPort = port;
    g_redirectTimer = 0.2f;
    g_redirectDirectLeft = ip.empty() ? 0 : 3;
    g_redirectLobbyClock = 0.0f;
    g_redirectLobbyRefresh = true;
    game.mpConnected = false;
    g_status = "Host left. Connecting to " + name + "...";
    AddChat(game, "", "The host left. " + name + " is the new host. Reconnecting...", false, 10.0f);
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
        AudioPlay(GameSound::Chat);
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
    MpLog("%s %s (%s)", ban ? "banning" : "kicking", name.c_str(), uid.c_str());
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

// Applies one world change. The host applies the request itself and sends the
// same event to every client; each client applies it, including the player who
// asked. originUid is the player who caused the change.
static bool ApplyEvent(Game& game, const std::string& payload, const std::string& originUid)
{
    std::vector<std::string> f = NetSplit(payload);
    if (f.empty())
        return false;
    bool self = (originUid == g_selfUid);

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
            AudioPlay(GameSound::Place);
            if (self) ShowGameMessage(game, "Stone block placed");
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
            AudioPlay(GameSound::Place);
            if (self) ShowGameMessage(game, "Campfire placed");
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
            if (box.fixed)
                continue;
            if (std::fabs(box.center.x - x) < 0.25f && std::fabs(box.center.y - y) < 0.25f &&
                std::fabs(box.center.z - z) < 0.25f)
            {
                bool isTree = box.tree;
                if (isTree)
                    game.removedTrees.push_back(box.center);
                game.boulders.erase(game.boulders.begin() + i);
                AudioPlay(isTree ? GameSound::Chop : GameSound::Break);
                if (self)
                {
                    if (isTree)
                    {
                        TryAddItem(game.inventory, ItemType::Branch, 1);
                        TryAddItem(game.inventory, ItemType::Stick, 1);
                        ShowGameMessage(game, "Tree chopped: +1 Branch, +1 Stick");
                    }
                    else
                    {
                        TryAddRock(game.inventory, 2);
                        ShowGameMessage(game, "Boulder broken: +2 Rocks");
                    }
                }
                return true;
            }
        }
        return false;
    }

    if (f[0] == "PICK" && f.size() >= 5)
    {
        // kind is the ItemType number of the item that was picked up.
        int kind = std::atoi(f[1].c_str());
        if (kind <= 0 || kind >= (int)ItemType::Count)
            return false;
        ItemType picked = (ItemType)kind;
        float x = (float)std::atof(f[2].c_str());
        float y = (float)std::atof(f[3].c_str());
        float z = (float)std::atof(f[4].c_str());
        std::vector<Item>* items = nullptr;
        switch (GetItemFamily(picked))
        {
            case ItemFamily::Rock: items = &game.rocks; break;
            case ItemFamily::Stick: items = &game.sticks; break;
            case ItemFamily::Plant: items = &game.plants; break;
            case ItemFamily::Food: items = &game.foods; break;
            default: break;
        }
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
        if (self)
        {
            if (TryAddItem(game.inventory, picked, 1))
            {
                ShowGameMessage(game, (std::string("+1 ") + GetItemTypeName(picked)).c_str());
            }
            AudioPlay(GameSound::Pickup);
        }
        return true;
    }

    if (f[0] == "DROP" && f.size() >= 5)
    {
        // kind is the ItemType number; it must be a loose world item.
        int kind = std::atoi(f[1].c_str());
        if (kind <= 0 || kind >= (int)ItemType::Count)
            return false;
        ItemType type = (ItemType)kind;
        ItemFamily family = GetItemFamily(type);
        if (family != ItemFamily::Rock && family != ItemFamily::Stick &&
            family != ItemFamily::Plant && family != ItemFamily::Food)
            return false;
        float x = (float)std::atof(f[2].c_str());
        float y = (float)std::atof(f[3].c_str());
        float z = (float)std::atof(f[4].c_str());
        if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z))
            return false;
        Item item;
        item.type = type;
        item.position = { x, y, z };
        item.velocity = { 0, 0, 0 };
        item.mass = GetItemMass(type);
        item.onGround = false;
        if (family == ItemFamily::Rock) game.rocks.push_back(item);
        else if (family == ItemFamily::Stick) game.sticks.push_back(item);
        else if (family == ItemFamily::Plant) game.plants.push_back(item);
        else game.foods.push_back(item);
        if (self)
            AudioPlay(GameSound::Place);
        return true;
    }

    if (f[0] == "FRUIT" && f.size() >= 4)
    {
        // Pick one apple from an apple tree.
        float x = (float)std::atof(f[1].c_str());
        float y = (float)std::atof(f[2].c_str());
        float z = (float)std::atof(f[3].c_str());
        for (auto& box : game.boulders)
        {
            if (!box.tree || box.treeKind != (int)TreeKind::Apple)
                continue;
            if (std::fabs(box.center.x - x) < 0.3f && std::fabs(box.center.y - y) < 0.3f && std::fabs(box.center.z - z) < 0.3f)
            {
                if (box.fruit <= 0)
                    return false;
                box.fruit--;
                if (self)
                {
                    TryAddItem(game.inventory, ItemType::Apple, 1);
                    ShowGameMessage(game, "Picked an Apple");
                    AudioPlay(GameSound::Pickup);
                }
                return true;
            }
        }
        return false;
    }

    if (f[0] == "BUSH" && f.size() >= 4)
    {
        // Harvest a berry bush. The bush stays and grows more later.
        float x = (float)std::atof(f[1].c_str());
        float y = (float)std::atof(f[2].c_str());
        float z = (float)std::atof(f[3].c_str());
        for (auto& plant : game.plants)
        {
            if (plant.type != ItemType::Bush)
                continue;
            if (std::fabs(plant.position.x - x) < 0.3f && std::fabs(plant.position.y - y) < 0.3f && std::fabs(plant.position.z - z) < 0.3f)
            {
                if (plant.variant != 0)
                    return false;
                plant.variant = 1;
                if (self)
                {
                    TryAddItem(game.inventory, ItemType::Berries, 1);
                    ShowGameMessage(game, "Picked Berries");
                    AudioPlay(GameSound::Pickup);
                }
                return true;
            }
        }
        return false;
    }

    if (f[0] == "BUSHGROW")
    {
        for (auto& plant : game.plants)
            if (plant.type == ItemType::Bush && plant.variant != 0)
                plant.variant = 0;
        return true;
    }

    if (f[0] == "REVIVE" && f.size() >= 2)
    {
        // A Medkit was used on this player: bring them back with 10 health.
        std::string targetUid = f[1];
        for (auto& remote : game.remotePlayers)
        {
            if (remote.uid == targetUid)
            {
                remote.dead = false;
                remote.deadAge = 0.0f;
            }
        }
        if (targetUid == g_selfUid && game.player.dead)
        {
            game.player.dead = false;
            game.player.health = std::min(game.player.maxHealth, 10.0f);
            game.player.bleeding = false;
            game.player.bleedTimer = 0.0f;
            game.player.heartPhase = 0.0f;
            game.player.velocity = { 0.0f, 0.0f, 0.0f };
            if (game.state == GameState::Dead)
                game.state = GameState::Playing;
            ShowGameMessage(game, "You were revived. Health 10.");
            AudioPlay(GameSound::Join);
        }
        return true;
    }

    if (f[0] == "HEAL" && f.size() >= 3)
    {
        // A bandage was used on this player: +health and stop bleeding.
        std::string targetUid = f[1];
        float amount = (float)std::atof(f[2].c_str());
        bool stopBleed = (f.size() > 3 && std::atoi(f[3].c_str()) != 0);
        if (!std::isfinite(amount) || amount < 0.0f || amount > 100.0f)
            return false;
        if (targetUid == g_selfUid && !game.player.dead)
        {
            game.player.health = std::min(game.player.maxHealth, game.player.health + amount);
            if (stopBleed)
            {
                game.player.bleeding = false;
                game.player.bleedTimer = 0.0f;
                game.player.bleedTick = 0.0f;
            }
            ShowGameMessage(game, "A friend bandaged you.");
        }
        return true;
    }
    return false;
}

// While reconnecting after a handoff: try the address the old host reported,
// then look for the new host's own entry in the Open worlds list. The new host
// publishes its public IP there, which also covers players on other networks.
static void UpdateRedirect(Game& game, float dt)
{
    if (!g_redirecting)
        return;

    // Give each attempt time to connect. A fast failure (connection refused)
    // also waits briefly, so the new host has time to open its port first.
    if (g_redirectTimer > 0.0f)
    {
        g_redirectTimer -= dt;
        if (g_redirectTimer > 0.0f)
            return;
        if (g_session.IsActive())
        {
            g_redirectTimer = 0.5f; // still connecting
            return;
        }
    }

    if (g_redirectDirectLeft > 0)
    {
        g_redirectDirectLeft--;
        std::string token, uid, name;
        bool verified = false;
        if (!GetSession(game, token, uid, name, verified))
        {
            g_redirectDirectLeft = 0;
            g_redirectTimer = 0.0f;
            return;
        }
        g_redirectTimer = 1.4f;
        g_status = "Host left. Connecting to " + g_redirectName + "...";
        MpLog("redirect: trying %s:%d as new host %s", g_redirectIp.c_str(), g_redirectPort, g_redirectName.c_str());
        if (!g_session.StartJoin(g_redirectIp, g_redirectPort, token, g_selfName))
            g_redirectDirectLeft = 0;
        return;
    }

    // Lobby lookup phase.
    g_redirectTimer = 2.0f;
    g_redirectLobbyClock += 2.0f;
    if (g_redirectLobbyClock > 30.0f)
    {
        g_redirecting = false;
        g_status = "The new host could not be reached. The world is closed for now.";
        MpLog("redirect: failed, new host not found");
        ResetWorld(game);
        game.state = GameState::Multiplayer;
        return;
    }
    if (g_devLocal)
        return;

    if (g_redirectLobbyRefresh)
    {
        AccountRefreshLobbies(game.account);
        g_redirectLobbyRefresh = false;
        return; // check the refreshed list on the next tick
    }
    g_redirectLobbyRefresh = true;

    AccountView view = AccountGetView(game.account);
    for (const auto& lobby : view.lobbies)
    {
        if (lobby.ownerUid != g_redirectUid || lobby.ip.empty() || lobby.port <= 0)
            continue;
        std::string token, uid, name;
        bool verified = false;
        if (!GetSession(game, token, uid, name, verified))
            return;
        g_redirectPort = lobby.port;
        g_status = "Host left. Connecting to " + g_redirectName + "...";
        MpLog("redirect: new host lobby found at %s:%d", lobby.ip.c_str(), lobby.port);
        g_redirectTimer = 1.4f;
        if (!g_session.StartJoin(lobby.ip, lobby.port, token, g_selfName))
            g_redirectLobbyRefresh = true;
        return;
    }
}

static void HandleMigrate(Game& game, const std::string& line, const std::vector<std::string>& f)
{
    if (f.size() < 7)
        return;
    std::string newUid = NetDecode(f[1]);
    std::string newName = NetDecode(f[2]);
    std::string newIp = NetDecode(f[3]);
    int newPort = std::atoi(f[4].c_str());
    std::string oldName = NetDecode(f[5]);
    std::string worldText = NetDecode(f[6]);
    MpLog("MIGRATE: new host %s (%s) at %s:%d, world \"%s\"", newName.c_str(), newUid.c_str(), newIp.c_str(), newPort, oldName.c_str());

    if (newUid == g_selfUid)
    {
        // This player is the new host: become the server and keep the world open.
        g_session.Stop();
        g_redirecting = false;

        Player savedPlayer = game.player;
        Inventory savedInventory = game.inventory;
        savedInventory.storageOpen = false;
        savedInventory.isHolding = false;
        std::string wanted = oldName.empty() ? game.mpWorldName : oldName;
        std::string localName = MakeLocalSharedName(wanted);

        LoadWorldFromText(game, worldText, localName);
        game.player = savedPlayer;
        game.inventory = savedInventory;
        game.currentWorldName = localName;
        game.remotePlayers.clear();
        game.hostingWorld = false;
        game.mpConnected = false;

        if (!StartHosting(game, localName))
        {
            g_status = "You are now the host, but the world server could not start. Port " + std::to_string(MultiplayerPort()) + " may be in use.";
            MpLog("become host failed: could not start hosting");
            ResetWorld(game);
            game.state = GameState::Multiplayer;
            return;
        }
        SaveWorld(game, localName);
        game.state = game.player.dead ? GameState::Dead : GameState::Playing;
        g_status = "You are now the host of \"" + localName + "\".";
        ShowGameMessage(game, "You are now the host.");
        AddChat(game, "", "The old host left. You are now the host. The world stays open.", false, 12.0f);
        MpLog("became host: local world \"%s\" on port %d", localName.c_str(), MultiplayerPort());
    }
    else
    {
        g_session.Stop();
        BeginRedirect(game, newUid, newName, newIp, newPort);
        MpLog("redirect: old host handed the world to %s, reconnecting", newName.c_str());
    }
    (void)line;
}

void MultiplayerUpdate(Game& game, float dt)
{
    std::string newStatus = g_session.TakeStatus();
    if (!newStatus.empty())
    {
        if (!g_redirecting)
            g_status = newStatus;
        MpLog("status: %s", newStatus.c_str());
    }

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
            bool rejoin = g_redirecting;
            g_redirecting = false;
            // Each player keeps their own bag and survival stats; the world
            // text carries the host's.
            float savedHunger = game.player.hunger;
            float savedThirst = game.player.thirst;
            float savedHealth = game.player.health;
            bool savedDead = game.player.dead;
            bool savedBleeding = game.player.bleeding;
            float savedBleedTimer = game.player.bleedTimer;
            LoadWorldFromText(game, worldText, "Multiplayer");
            bool oldHostWorldVersion = IsOldWorldVersion(game.worldGameVersion);
            std::string oldHostWorldLabel = WorldVersionLabel(game.worldGameVersion);
            game.player.hunger = savedHunger;
            game.player.thirst = savedThirst;
            game.player.health = savedHealth;
            game.player.dead = savedDead;
            game.player.bleeding = savedBleeding;
            game.player.bleedTimer = savedBleedTimer;
            game.player.heartPhase = 0.0f;
            InitInventory(game.inventory);
            game.player.position.x += 1.5f;
            game.player.position.z += 1.5f;
            float floorY = Terrain::FloorHeight(game.player.position.x, game.player.position.z);
            if (game.player.position.y < floorY + PLAYER_HALF_SIZE.y + 0.05f)
                game.player.position.y = floorY + PLAYER_HALF_SIZE.y + 0.05f;
            game.player.velocity = { 0, 0, 0 };
            game.currentWorldName.clear();
            game.hostingWorld = false;
            game.mpConnected = true;
            game.mpWorldName = g_hostName + "'s world";
            game.remotePlayers.clear();
            game.chatLog.clear();
            game.state = game.player.dead ? GameState::Dead : GameState::Playing;
            g_status.clear();
            AudioPlay(GameSound::Join);
            AddChat(game, "", rejoin ? "Reconnected to " + g_hostName + "'s world." : "Joined " + g_hostName + "'s world.", false, 10.0f);
            if (oldHostWorldVersion)
            {
                AddChat(game, "", "Warning: this world was saved with " + oldHostWorldLabel + ". You are running " + Styles::game_version + ". Some things may not work correctly.", false, 15.0f);
                ShowGameMessage(game, "Warning: this world was made with an older version.");
            }
            MpLog("WELCOME: joined %s's world as %s (%s)%s", g_hostName.c_str(), g_selfName.c_str(), g_selfUid.c_str(), rejoin ? " [rejoin]" : "");
        }
        else if (tag == "DENIED" && f.size() >= 2)
        {
            std::string reason = NetDecode(f[1]);
            g_session.Stop();
            game.mpConnected = false;
            game.hostingWorld = false;
            MpLog("DENIED: %s", reason.c_str());
            if (g_redirecting)
            {
                g_redirectDirectLeft = 0;
                g_redirectTimer = 2.0f;
                g_redirectLobbyRefresh = true;
            }
            else
            {
                g_status = reason;
                AudioPlay(GameSound::Deny);
            }
        }
        else if (tag == "KICK" && f.size() >= 2)
        {
            std::string reason = NetDecode(f[1]);
            bool wasInWorld = game.mpConnected && !game.hostingWorld;
            g_session.Stop();
            game.mpConnected = false;
            game.hostingWorld = false;
            game.remotePlayers.clear();
            MpLog("KICK: %s", reason.c_str());
            if (g_redirecting)
            {
                // The new host refused us; try again through the lobby list,
                // then give up cleanly.
                g_redirectDirectLeft = 0;
                g_redirectTimer = 2.0f;
                g_redirectLobbyRefresh = true;
                continue;
            }
            if (wasInWorld)
            {
                g_status = "You left the world: " + reason;
                AudioPlay(GameSound::Leave);
                ResetWorld(game);
                game.state = GameState::Multiplayer;
            }
            else
            {
                g_status = reason;
                AudioPlay(GameSound::Deny);
            }
        }
        else if (tag == "NET" && f.size() >= 2)
        {
            std::string reason = NetDecode(f[1]);
            MpLog("NET: %s", reason.c_str());
            g_session.Stop();
            if (g_redirecting)
            {
                // Connection to the new host failed; the redirect loop retries.
                game.mpConnected = false;
                g_redirectTimer = 0.0f;
                g_redirectLobbyRefresh = true;
                g_status = "Host left. Connecting to " + g_redirectName + "...";
                continue;
            }
            if (game.mpConnected || game.hostingWorld)
                g_status = reason;
            bool wasInWorld = game.mpConnected && !game.hostingWorld;
            game.mpConnected = false;
            game.hostingWorld = false;
            game.remotePlayers.clear();
            if (wasInWorld)
            {
                AudioPlay(GameSound::Leave);
                ResetWorld(game);
                game.state = GameState::Multiplayer;
            }
        }
        else if (tag == "MIGRATE")
        {
            HandleMigrate(game, line, f);
            // The old connection is finished. Drop any leftover lines from it
            // (such as the "connection lost" notice) so they cannot stop the
            // new host session this player may have just started.
            break;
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
            bool wasDead = target->dead;
            target->dead = (f.size() > 8 && std::atoi(f[8].c_str()) != 0);
            target->bleeding = (f.size() > 10 && std::atoi(f[10].c_str()) != 0);
            if (target->dead && !wasDead)
                target->deadAge = 0.0f;
            if (!target->dead)
                target->deadAge = 0.0f;
        }
        else if (tag == "LEAVE" && f.size() >= 2)
        {
            std::string uid = NetDecode(f[1]);
            for (size_t i = 0; i < game.remotePlayers.size(); i++)
            {
                if (game.remotePlayers[i].uid == uid)
                {
                    if (game.state == GameState::Playing)
                    {
                        AddChat(game, "", game.remotePlayers[i].name + " left the world.", false, 6.0f);
                        AudioPlay(GameSound::Leave);
                    }
                    game.remotePlayers.erase(game.remotePlayers.begin() + i);
                    break;
                }
            }
        }
        else if (tag == "JOIN" && f.size() >= 3)
        {
            if (game.state == GameState::Playing)
            {
                AddChat(game, "", NetDecode(f[2]) + " joined the world.", false, 6.0f);
                AudioPlay(GameSound::Join);
            }
        }
        else if (tag == "CHAT" && f.size() >= 4)
        {
            std::string uid = NetDecode(f[1]);
            if (uid == g_selfUid)
                continue;
            AddChat(game, NetDecode(f[2]), NetDecode(f[3]), false);
            AudioPlay(GameSound::Chat);
        }
        else if (tag == "REQ" && f.size() >= 3 && game.hostingWorld)
        {
            std::string uid = NetDecode(f[1]);
            std::string payload = line.substr(line.find('|', line.find('|') + 1) + 1);
            if (ApplyEvent(game, payload, uid))
            {
                g_session.Send("EV|" + NetEncode(uid) + "|" + payload);
                MpLog("REQ from %s applied and sent to all: %s", uid.c_str(), f.size() > 1 ? payload.substr(0, 20).c_str() : "");
            }
        }
        else if (tag == "EV" && f.size() >= 3 && !game.hostingWorld)
        {
            std::string uid = NetDecode(f[1]);
            std::string payload = line.substr(line.find('|', line.find('|') + 1) + 1);
            ApplyEvent(game, payload, uid);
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

    // Count how long each other player has been dead, for the 10 second
    // Medkit revive window.
    for (auto& remote : game.remotePlayers)
        if (remote.dead)
            remote.deadAge += dt;

    UpdateRedirect(game, dt);

    // Send this player's position to the host (or to every client when hosting).
    g_sendTimer += dt;
    if (g_sendTimer >= 0.066f && game.mpConnected)
    {
        g_sendTimer = 0.0f;
        Player& p = game.player;
        std::string state = Fmt(p.position.x) + "|" + Fmt(p.position.y) + "|" + Fmt(p.position.z) + "|" +
            Fmt(p.yaw) + "|" + Fmt(p.pitch) + "|" + (p.dead ? "1" : "0") + "|0|" + (p.bleeding ? "1" : "0");
        if (game.hostingWorld)
            g_session.Send("P|" + NetEncode(g_selfUid) + "|" + NetEncode(g_selfName) + "|" + state);
        else
            g_session.Send("P|" + state);
    }

    if (!game.hostingWorld)
        return;

    if (!g_session.IsActive())
    {
        // The host socket could not start or stopped.
        if (g_status.empty())
            g_status = "Hosting stopped.";
        MpLog("hosting stopped: %s", g_status.c_str());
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
        if (game.mpPublic)
            PublishLobby(game);
    }
    g_saveTimer += dt;
    if (g_saveTimer >= 15.0f)
    {
        g_saveTimer = 0.0f;
        if (!game.mpWorldName.empty())
            SaveWorld(game, game.mpWorldName);
    }
}

void MultiplayerSetDevLocal(bool on, const std::string& name)
{
    g_devLocal = on;
    g_devName = name.empty() ? std::string("Tester") : name;
    NetSetDevLocal(on);
}

bool MultiplayerDevHost(Game& game, const std::string& worldName, bool createNew)
{
    g_devLocal = true;
    NetSetDevLocal(true);
    if (g_devName.empty())
        g_devName = "Host";
    g_selfName = g_devName;
    g_selfUid = "dev-" + g_selfName;

    if (createNew)
    {
        GenerateWorld(game);
        game.currentWorldName = worldName;
        SaveWorld(game, worldName);
    }
    else if (!LoadWorld(game, worldName))
    {
        return false;
    }
    g_redirecting = false;
    game.remotePlayers.clear();
    game.chatLog.clear();
    if (!StartHosting(game, worldName))
        return false;
    g_status = "Hosting \"" + worldName + "\" on port " + std::to_string(MultiplayerPort()) + ".";
    AddChat(game, "", "World is open on port " + std::to_string(MultiplayerPort()) + ".", false, 12.0f);
    game.state = GameState::Playing;
    return true;
}

bool MultiplayerDevJoin(Game& game, const std::string& ip, int port)
{
    g_devLocal = true;
    NetSetDevLocal(true);
    g_selfName = g_devName.empty() ? std::string("Tester") : g_devName;
    g_hostUid.clear();
    g_hostName.clear();
    g_redirecting = false;
    game.hostingWorld = false;
    game.mpConnected = false;
    game.mpWorldName = "Connecting...";
    g_sendTimer = 0.0f;
    g_status = "Connecting to " + ip + ":" + std::to_string(port) + "...";
    game.state = GameState::Multiplayer; // MultiplayerUpdate runs while connecting
    MpLog("dev joining %s:%d as %s", ip.c_str(), port, g_selfName.c_str());
    if (!g_session.StartJoin(ip, port, "localdev", g_selfName))
    {
        g_status = "Could not start the connection.";
        return false;
    }
    return true;
}
