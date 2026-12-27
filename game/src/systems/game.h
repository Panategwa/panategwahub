#pragma once
#include "raylib.h"
#include <vector>
#include <string>
#include "account.h"

enum class GameState
{
    MainMenu,
    WorldSelection,
    Playing,
    Paused,
    Multiplayer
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
    Empty,
    Rock,
    Stick,
    Plant,
    Campfire,   // crafted: placeable fire
    Pickaxe,    // crafted: breaks boulders
    Block       // crafted: placeable stone block
};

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

struct BoxCollider
{
    Vector3 center;
    Vector3 halfSize;
    bool placed = false; // true for stone blocks placed by the player
    bool tree = false;   // true for a tree trunk (chopped with the pickaxe)
};

struct RemotePlayer
{
    std::string uid;
    std::string name;
    Vector3 position = { 0.0f, 0.0f, 0.0f };
    float yaw = 0.0f;
    float pitch = 0.0f;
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
};

struct Player
{
    Vector3 position;
    Vector3 velocity;
    float yaw;
    float pitch;
    bool onGround;
    float stamina = 100.0f;
    float maxStamina = 100.0f;
    float timeSinceSprintEnded = 0.0f; // Timer for regen delay
    float mass = 1.0f; // Player mass for physics
};

struct Game
{
    GameState state = GameState::MainMenu;
    bool running = true;
    bool cursorHidden = false;

    Player player{};
    Inventory inventory{};
    std::vector<BoxCollider> boulders;
    std::vector<Item> rocks;
    std::vector<Item> sticks;
    std::vector<Item> plants;
    RenderTexture2D target;
    std::string currentWorldName = "";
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
    char chatInput[161] = "";
    std::vector<ChatEntry> chatLog;
};

void InitGame(Game& game);
void ResetWorld(Game& game);
void ResetPlayer(Player& player);

void UpdateGameplay(Game& game, int screenWidth, int screenHeight);
void DrawGameScene(const Game& game, int screenWidth, int screenHeight);

// Terrain
float GetTerrainHeight(float x, float z);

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
