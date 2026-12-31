#pragma once
#include "raylib.h"
#include <cmath>
#include <vector>
#include <string>
#include "account.h"

enum class GameState
{
    MainMenu,
    WorldSelection,
    Playing,
    Paused,
    Multiplayer,
    Dead
};

enum class MainMenuAction
{
    None,
    Play,
    Account,
    Multiplayer,
    Settings,
    CreateWorld,
    DeleteWorld,
    RenameWorld,
    ConfirmRenameWorld,
    Quit
};

struct WorldData
{
    std::string name;
    bool friendsAllowed = false;
    std::string gameVersion; // version that saved this world; empty for old saves
};

enum class PauseMenuAction
{
    None,
    Resume,
    ExitToMenu,
    Quit,
    ToggleFriends,
    OpenMpPanel,
    OpenSettings
};

enum class ItemType
{
    Empty = 0,
    Rock = 1,
    Stick = 2,
    Plant = 3,
    Campfire = 4,   // crafted: placeable fire
    Pickaxe = 5,    // crafted: breaks boulders and chops trees
    Block = 6,      // crafted: placeable stone block

    // Stick family
    Twig = 7,
    Branch = 8,

    // Rock family
    Flint = 9,
    MossRock = 10,

    // Plant family
    Fern = 11,
    Flower = 12,
    Herb = 13,      // edible: restores health
    Bush = 14,      // berry bush (world plant, harvest for berries)

    // Food
    Apple = 15,
    Berries = 16,

    // Medical items
    Bandage = 17,   // heals 10 health and stops bleeding (self or a friend)
    Medkit = 18,    // revives a dead friend when held with E for 5 seconds

    Count = 19
};

enum class DeathMenuAction
{
    None,
    Respawn,
    MainMenu
};

// Resource family of an item. Items of the same family share inventory
// recipes (any rock counts as "Rock") and the same world item list.
enum class ItemFamily
{
    None,
    Rock,
    Stick,
    Plant,
    Food
};

inline ItemFamily GetItemFamily(ItemType type)
{
    switch (type)
    {
        case ItemType::Rock:
        case ItemType::Flint:
        case ItemType::MossRock: return ItemFamily::Rock;
        case ItemType::Stick:
        case ItemType::Twig:
        case ItemType::Branch: return ItemFamily::Stick;
        case ItemType::Plant:
        case ItemType::Fern:
        case ItemType::Flower:
        case ItemType::Herb:
        case ItemType::Bush: return ItemFamily::Plant;
        case ItemType::Apple:
        case ItemType::Berries: return ItemFamily::Food;
        default: return ItemFamily::None;
    }
}

// Items the player can eat.
inline bool IsEdibleItem(ItemType type)
{
    return type == ItemType::Apple || type == ItemType::Berries || type == ItemType::Herb;
}

// Items on the ground that block the player (small things like twigs, flowers
// and fruit can be walked through).
inline bool IsSolidWorldItem(ItemType type)
{
    switch (type)
    {
        case ItemType::Rock:
        case ItemType::Flint:
        case ItemType::MossRock:
        case ItemType::Stick:
        case ItemType::Branch:
        case ItemType::Plant:
        case ItemType::Bush: return true;
        default: return false;
    }
}

inline const char* GetItemTypeName(ItemType type)
{
    switch (type)
    {
        case ItemType::Rock: return "Rock";
        case ItemType::Stick: return "Stick";
        case ItemType::Plant: return "Plant";
        case ItemType::Campfire: return "Campfire";
        case ItemType::Pickaxe: return "Stone Pickaxe";
        case ItemType::Block: return "Stone Block";
        case ItemType::Twig: return "Twig";
        case ItemType::Branch: return "Branch";
        case ItemType::Flint: return "Flint";
        case ItemType::MossRock: return "Mossy Rock";
        case ItemType::Fern: return "Fern";
        case ItemType::Flower: return "Wildflower";
        case ItemType::Herb: return "Healing Herb";
        case ItemType::Bush: return "Berry Bush";
        case ItemType::Apple: return "Apple";
        case ItemType::Berries: return "Berries";
        case ItemType::Bandage: return "Bandage";
        case ItemType::Medkit: return "Medkit";
        case ItemType::Empty:
        default: return "None";
    }
}

struct ItemStack
{
    ItemType type = ItemType::Empty;
    int count = 0;
};

static const Vector3 PLAYER_HALF_SIZE = { 0.25f, 0.90f, 0.25f };

// The explored map is a MAP_CELLS x MAP_CELLS grid over the whole world.
static constexpr int MAP_CELLS = 64;

// Where the selected item would go, and why the game would refuse the move.
struct PlacementPreview
{
    bool hasItem = false; // an item is selected for placing
    bool valid = false;   // the game would accept the move
    ItemType type = ItemType::Empty;
    Vector3 position = { 0.0f, 0.0f, 0.0f };
    const char* reason = ""; // why it is not valid
};

struct Inventory
{
    static constexpr int SLOT_COUNT = 9;
    static constexpr int HOTBAR_COUNT = 3;

    ItemStack slots[SLOT_COUNT];
    int selectedHotbar = 0;
    int selectedSlot = -1;
    bool storageOpen = false;
    bool showDropPreview = false;

    ItemStack heldItem;
    bool isHolding;
    bool selectedItemPanelOpen = false;
};

// Tree kinds (BoxCollider::treeKind when tree is true)
enum class TreeKind
{
    Oak = 0,
    Pine = 1,
    Birch = 2,
    Apple = 3
};

struct BoxCollider
{
    Vector3 center;
    Vector3 halfSize;
    bool placed = false;   // true for stone blocks placed by the player
    bool fixed = false;    // true for static crash-site parts (ship, rim rocks)
    bool tree = false;     // true for a tree trunk (chopped with the pickaxe)
    int treeKind = 0;      // TreeKind; 0 = oak for old blocks
    int fruit = 0;         // apples left on an apple tree
};

struct RemotePlayer
{
    std::string uid;
    std::string name;
    Vector3 position = { 0.0f, 0.0f, 0.0f };
    float yaw = 0.0f;
    float pitch = 0.0f;
    bool dead = false;       // lying down, can be revived for a short time
    bool bleeding = false;   // a friend can stop this with a bandage
    float deadAge = 0.0f;    // seconds since this player was seen dead
};

struct ChatEntry
{
    std::string name;
    std::string text;
    float timer = 9.0f;
    bool mine = false;
};

struct Item
{
    ItemType type;
    Vector3 position;
    Vector3 velocity;
    float mass;
    bool onGround;
    int variant = 0; // e.g. berry bush: 0 = has berries, 1 = picked
};

struct Player
{
    Vector3 position;
    Vector3 velocity;
    float yaw;
    float pitch;
    bool onGround;
    // Current half height of the body box. Crouching and sliding lower it,
    // and position.y moves with it so the feet stay on the ground.
    float halfHeight = 0.90f;
    bool sliding = false;
    float slideSpeed = 0.0f;
    float slideCooldown = 0.0f; // seconds until the next slide is allowed
    float slideDirX = 0.0f;
    float slideDirZ = 0.0f;
    bool jumpCharging = false;  // Space is held down on the ground
    float jumpHold = 0.0f;      // seconds Space has been held (max 1)
    float jumpCharge = 0.0f;    // jumpHold / 1, from 0 to 1
    float stamina = 100.0f;
    float maxStamina = 100.0f;
    float timeSinceSprintEnded = 0.0f; // Timer for regen delay
    float mass = 1.0f; // Player mass for physics
    float hunger = 100.0f;
    float maxHunger = 100.0f;
    float thirst = 100.0f;
    float maxThirst = 100.0f;
    float health = 100.0f;
    float maxHealth = 100.0f;
    bool dead = false;          // dead players see the death screen
    bool bleeding = false;      // loses health over time until a bandage or time stops it
    float bleedTimer = 0.0f;    // seconds until bleeding stops by itself
    float bleedTick = 0.0f;     // time since the last bleeding damage tick
    float heartPhase = 0.0f;    // 0..1 loop shared by the heartbeat sound and the screen pulse
};

// How bad the low-health effects are: 0 at 50 health or more, 1 near 0 health.
// The effects grow gradually as health drops below 50.
inline float LowHealthSeverity(const Player& player)
{
    if (player.dead || player.health <= 0.0f)
        return 1.0f;
    if (player.health >= 50.0f)
        return 0.0f;
    return (50.0f - player.health) / 50.0f;
}

// Heart rate in beats per minute. It rises as health drops.
inline float HeartbeatBpm(float severity)
{
    return 58.0f + 78.0f * severity;
}

// Two-thump heartbeat shape for a 0..1 phase. Peaks line up with the sound.
inline float HeartbeatPulse(float phase)
{
    auto bump = [phase](float center, float width) {
        float d = phase - center;
        return std::exp(-(d * d) / (2.0f * width * width));
    };
    float v = bump(0.10f, 0.055f) + 0.65f * bump(0.36f, 0.050f);
    return v > 1.0f ? 1.0f : v;
}

// Where the player spawns in a world: right beside the wreck, at the south
// rim of the crash crater, looking at the crashed ship.
inline Vector3 ShipSpawnPoint()
{
    return { 0.0f, 0.0f, 37.2f };
}

// Eye height above the feet. The eye stays 0.6 above the top of the body box,
// so it drops when the player crouches or slides.
inline float PlayerEyeHeight(const Player& player)
{
    return player.halfHeight + 0.6f;
}

struct Game
{
    GameState state = GameState::MainMenu;
    bool running = true;
    bool cursorHidden = false;

    Player player{};
    Inventory inventory{};
    std::vector<BoxCollider> boulders;
    std::vector<Item> rocks;   // Rock, Flint, MossRock
    std::vector<Item> sticks;  // Stick, Twig, Branch
    std::vector<Item> plants;  // Plant, Fern, Flower, Herb, Bush
    std::vector<Item> foods;   // apples and berries lying on the ground
    double worldTime = 0.0;        // seconds since the world started (one day = 33 minutes)
    float fruitFallTimer = 6.0f;   // seconds until the next apple falls
    float bushRegrowTimer = 45.0f; // seconds until picked bushes grow berries
    bool warnedHunger = false;
    bool warnedThirst = false;
    RenderTexture2D target;
    std::string currentWorldName = "";
    std::string worldGameVersion = ""; // game_version loaded from the current world file
    bool friendsAllowed = false;
    float saveToastTimer = 0.0f; // > 0 while the "World saved" notice is shown

    std::vector<unsigned char> explored; // MAP_CELLS*MAP_CELLS, 1 = seen by the player
    bool mapOpen = false;                // true while the M map overlay is shown

    // Crafting
    std::vector<Item> campfires;         // placed campfires (position = base center)
    bool craftingOpen = false;           // true while the C crafting overlay is shown

    // Short notice shown in the game ("Crafted Campfire", "+2 Rocks", ...)
    std::string message;
    float messageTimer = 0.0f;

    // Panategwa Hub account (sign in, friends and messages)
    Account account;
    bool accountOpen = false;

    // Trees chopped by the player (stored as trunk positions in the save)
    std::vector<Vector3> removedTrees;

    // Multiplayer
    std::vector<RemotePlayer> remotePlayers;
    std::vector<std::string> mpWhitelist; // uids allowed to join a whitelisted world
    std::vector<std::string> mpBanned;    // uids banned from this world
    bool mpWhitelistOnly = false;
    bool hostingWorld = false;
    bool mpConnected = false;
    std::string mpWorldName;
    bool chatTyping = false;
    bool mpPanelOpen = false;
    bool mpKeepOpen = true;  // host setting: hand the world to another player on leave
    bool mpPublic = true;    // host setting: show this world in the Open worlds list
    bool settingsOpen = false;
    // Co-op action hold (revive with a Medkit, bandage a friend).
    int holdKind = 0;            // 0 = none, 1 = revive, 2 = bandage
    float holdProgress = 0.0f;
    float holdNeeded = 1.0f;
    std::string holdTargetUid;
    std::string holdLabel;
    char chatInput[161] = "";
    std::vector<ChatEntry> chatLog;
};

void InitGame(Game& game);
void ResetWorld(Game& game);
void ResetPlayer(Player& player);
void RespawnPlayer(Game& game);

void UpdateGameplay(Game& game, int screenWidth, int screenHeight);
void DrawGameScene(const Game& game, int screenWidth, int screenHeight);

// Terrain
float GetTerrainHeight(float x, float z);

// Size of an item in the world (half extents), used by collision, pickup and
// build preview. Also the mass used when an item falls.
Vector3 GetItemHalfExtents(ItemType type);
float GetItemMass(ItemType type);

// Unified drop/place: spawns the selected item where the player is looking.
void TryDropSelectedItem(Game& game);

// Works out the exact place the selected item would go (same rules as the
// real placement). Used by build mode and by TryDropSelectedItem so the ghost
// and the real item always match.
PlacementPreview ComputePlacement(const Game& game, ItemType type);
ItemType GetSelectedPlaceableType(const Game& game);

// Shows the error toast in the main menu / world selection screens.
void ShowMenuError(const char* message);

MainMenuAction DrawMainMenu(int screenWidth, int screenHeight);
MainMenuAction DrawWorldSelection(int screenWidth, int screenHeight);
PauseMenuAction DrawPauseMenu(int screenWidth, int screenHeight);
DeathMenuAction DrawDeathScreen(int screenWidth, int screenHeight);

// World system functions
std::vector<WorldData> GetWorldList();
bool SaveWorld(const Game& game, const std::string& worldName);
bool LoadWorld(Game& game, const std::string& worldName);
bool LoadWorldFromText(Game& game, const std::string& text, const std::string& worldName);
std::string SaveWorldToText(const Game& game);
void GenerateWorld(Game& game);
bool IsValidWorldName(const std::string& worldName);
bool WorldExists(const std::string& worldName);
bool DeleteWorld(const std::string& worldName);
bool RenameWorld(const std::string& oldName, const std::string& newName);
// True when a saved world version is not the current game_version.
bool IsOldWorldVersion(const std::string& savedVersion);
// Readable label for a saved world version ("an older version" when empty).
std::string WorldVersionLabel(const std::string& savedVersion);
