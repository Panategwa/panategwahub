#include "game.h"
#include "inventory.h"
#include "crafting.h"
#include "multiplayer.h"
#include "audio.h"
#include "input.h"
#include "settings.h"
#include "../ui/inventory.h"
#include "../ui/selected_item.h"
#include "../ui/stamina.h"
#include "../ui/styles.h"
#include "texture.h"
#include "terrain.h"
#include "sky.h"
#include "movement.h"
#include "camera.h"
#include "collision.h"
#include "gravity.h"
#include "raymath.h"
#include "rlgl.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <filesystem>
#include <sstream>
#include <cstdlib>

// Upper limit for item counts read from a save file, so a damaged file cannot
// create an endless number of items.
static const int MAX_SAVED_ITEMS = 20000;

static const float PICKUP_RANGE = 3.0f;
static const float PLACE_RANGE = 4.0f; // arm's-length reach for placing and dropping items
static const float EXPLORE_RADIUS = 26.0f; // world units around the player shown on the map
static const float GRID_SIZE = 100.0f;
static const float ROCK_SIZE = 0.9f;
static const float STICK_WIDTH = 0.8f;
static const float STICK_DEPTH = 0.35f;
static const float STICK_HEIGHT = 0.35f;
static const float PLANT_SIZE = 1.0f;
static const float PLAYER_MODEL_WIDTH = 0.3f;
static const float PLAYER_MODEL_HEIGHT = 1.8f;
static const float PLAYER_MODEL_DEPTH = 0.3f;
static const float STAND_MODEL_HALF_HEIGHT = 0.90f;
static std::string FmtCoord(float value);

// Boulders are large static world obstacles (bigger rocks, not pickable)
static const float BOULDER_HALF = 1.2f;

// Per-axis half-extents of an item, used for accurate collision/placement.
Vector3 GetItemHalfExtents(ItemType type)
{
    switch (type)
    {
        case ItemType::Rock:     return { 0.45f, 0.45f, 0.45f };
        case ItemType::Flint:    return { 0.33f, 0.30f, 0.33f };
        case ItemType::MossRock: return { 0.42f, 0.40f, 0.42f };
        case ItemType::Stick:    return { 0.40f, 0.175f, 0.175f };
        case ItemType::Twig:     return { 0.22f, 0.08f, 0.08f };
        case ItemType::Branch:   return { 0.62f, 0.16f, 0.16f };
        case ItemType::Plant:    return { 0.50f, 0.50f, 0.50f };
        case ItemType::Fern:     return { 0.42f, 0.30f, 0.42f };
        case ItemType::Flower:   return { 0.20f, 0.32f, 0.20f };
        case ItemType::Herb:     return { 0.30f, 0.25f, 0.30f };
        case ItemType::Bush:     return { 0.55f, 0.45f, 0.55f };
        case ItemType::Apple:    return { 0.16f, 0.16f, 0.16f };
        case ItemType::Berries:  return { 0.14f, 0.10f, 0.14f };
        case ItemType::Campfire: return { 0.35f, 0.15f, 0.35f };
        case ItemType::Pickaxe:  return { 0.4f, 0.1f, 0.1f };
        case ItemType::Block:    return { 0.5f, 0.5f, 0.5f };
        default:                 return { 0.45f, 0.45f, 0.45f };
    }
}

float GetItemMass(ItemType type)
{
    switch (type)
    {
        case ItemType::Rock:
        case ItemType::Flint:
        case ItemType::MossRock: return 2.0f;
        case ItemType::Twig: return 0.2f;
        case ItemType::Branch: return 0.7f;
        case ItemType::Apple:
        case ItemType::Berries: return 0.2f;
        case ItemType::Fern:
        case ItemType::Flower:
        case ItemType::Herb:
        case ItemType::Bush: return 0.8f;
        case ItemType::Stick: return 0.5f;
        default: return 1.0f;
    }
}

static void PushWorldItem(Game& game, ItemType type, Vector3 pos, int variant = 0)
{
    Item item;
    item.type = type;
    item.position = pos;
    item.velocity = { 0.0f, 0.0f, 0.0f };
    item.mass = GetItemMass(type);
    item.onGround = true;
    item.variant = variant;
    switch (GetItemFamily(type))
    {
        case ItemFamily::Rock: game.rocks.push_back(item); break;
        case ItemFamily::Stick: game.sticks.push_back(item); break;
        case ItemFamily::Plant: game.plants.push_back(item); break;
        case ItemFamily::Food: game.foods.push_back(item); break;
        default: break;
    }
}

// Places one loose item on dry land, resting on the terrain.
static bool PlaceWorldItem(Game& game, ItemType type, float x, float z)
{
    if (std::fabs(x) > Terrain::Limit - 2.0f || std::fabs(z) > Terrain::Limit - 2.0f)
        return false;
    float ground = Terrain::Height(x, z);
    if (ground < Terrain::WaterLevel + 0.15f)
        return false;
    Vector3 half = GetItemHalfExtents(type);
    PushWorldItem(game, type, { x, ground + half.y + 0.02f, z });
    return true;
}

static void AddTreeAt(Game& game, float x, float z, TreeKind kind, int fruit)
{
    float ground = Terrain::Height(x, z);
    BoxCollider tree;
    tree.center = { x, ground + 1.3f, z };
    tree.halfSize = { 0.35f, 1.3f, 0.35f };
    tree.tree = true;
    tree.treeKind = (int)kind;
    tree.fruit = (kind == TreeKind::Apple) ? fruit : 0;
    game.boulders.push_back(tree);
}

static bool NearAnyBoulder(const Game& game, float x, float z, float minDist)
{
    for (const auto& box : game.boulders)
    {
        float dx = box.center.x - x, dz = box.center.z - z;
        if (dx * dx + dz * dz < minDist * minDist) return true;
    }
    return false;
}

static bool NearAnyItem(const Game& game, float x, float z, float minDist)
{
    auto near = [&](const std::vector<Item>& items) {
        for (const auto& item : items)
        {
            float dx = item.position.x - x, dz = item.position.z - z;
            if (dx * dx + dz * dz < minDist * minDist) return true;
        }
        return false;
    };
    return near(game.rocks) || near(game.sticks) || near(game.plants) || near(game.foods);
}

// Builds the natural world: starter items near the spawn point, then rocks,
// sticks, plants, bushes and four kinds of trees spread over the whole map.
static void PopulateWorld(Game& game)
{
    // Starter items close to the spawn point (0, 40), so the player can try
    // everything at once: picking up, berries, fruit and drinking.
    const struct { ItemType type; float x; float z; } starter[] = {
        { ItemType::Rock, 3.0f, 37.0f }, { ItemType::Flint, -3.0f, 42.0f },
        { ItemType::MossRock, 4.5f, 43.0f }, { ItemType::Rock, -4.5f, 36.0f },
        { ItemType::Twig, 2.0f, 39.0f }, { ItemType::Stick, -2.0f, 38.0f },
        { ItemType::Branch, 5.5f, 40.0f }, { ItemType::Twig, -5.5f, 41.0f },
        { ItemType::Flower, 1.0f, 42.0f }, { ItemType::Flower, -3.0f, 39.5f },
        { ItemType::Fern, 3.0f, 35.5f }, { ItemType::Herb, -1.5f, 36.0f },
        { ItemType::Plant, 2.5f, 44.5f }, { ItemType::Bush, -4.5f, 43.5f },
        { ItemType::Bush, 6.5f, 36.5f }, { ItemType::Herb, 0.5f, 34.5f }
    };
    for (const auto& s : starter)
        PlaceWorldItem(game, s.type, s.x, s.z);

    // Two fixed trees close to spawn: an apple tree (fruit) and a birch.
    if (Terrain::Height(8.5f, 34.0f) >= Terrain::WaterLevel + 0.8f)
        AddTreeAt(game, 8.5f, 34.0f, TreeKind::Apple, 3);
    if (Terrain::Height(-9.0f, 45.0f) >= Terrain::WaterLevel + 0.8f)
        AddTreeAt(game, -9.0f, 45.0f, TreeKind::Birch, 0);

    unsigned int state = 20261227u;
    auto next = [&state]() { state = state * 1664525u + 1013904223u; return state; };
    auto randPos = [&]() {
        float x = ((float)(next() % 20001) / 20000.0f * 2.0f - 1.0f) * (Terrain::Limit - 5.0f);
        float z = ((float)(next() % 20001) / 20000.0f * 2.0f - 1.0f) * (Terrain::Limit - 5.0f);
        return Vector2{ x, z };
    };

    // Trees first, so items can keep clear of the trunks.
    const struct { TreeKind kind; int count; } treeMix[] = {
        { TreeKind::Oak, 32 }, { TreeKind::Pine, 22 }, { TreeKind::Birch, 18 }, { TreeKind::Apple, 14 }
    };
    for (const auto& mix : treeMix)
    {
        int placed = 0;
        for (int attempt = 0; attempt < 3000 && placed < mix.count; attempt++)
        {
            Vector2 p = randPos();
            if (std::fabs(p.x) < 6.0f && std::fabs(p.y - 40.0f) < 6.0f)
                continue; // keep the spawn point clear
            if (Terrain::Height(p.x, p.y) < Terrain::WaterLevel + 0.8f)
                continue;
            if (NearAnyBoulder(game, p.x, p.y, 4.0f))
                continue;
            if (NearAnyItem(game, p.x, p.y, 2.2f))
                continue;
            int fruit = (mix.kind == TreeKind::Apple) ? 2 + (int)(next() % 3) : 0;
            AddTreeAt(game, p.x, p.y, mix.kind, fruit);
            placed++;
        }
    }

    const struct { ItemType type; int count; } itemMix[] = {
        { ItemType::Rock, 70 }, { ItemType::Flint, 28 }, { ItemType::MossRock, 26 },
        { ItemType::Twig, 80 }, { ItemType::Stick, 50 }, { ItemType::Branch, 32 },
        { ItemType::Plant, 55 }, { ItemType::Fern, 50 }, { ItemType::Flower, 45 },
        { ItemType::Herb, 30 }, { ItemType::Bush, 28 }
    };
    for (const auto& mix : itemMix)
    {
        int placed = 0;
        for (int attempt = 0; attempt < 4000 && placed < mix.count; attempt++)
        {
            Vector2 p = randPos();
            if (std::fabs(p.x) < 2.5f && std::fabs(p.y - 40.0f) < 2.5f)
                continue; // keep the spawn point clear
            if (Terrain::Height(p.x, p.y) < Terrain::WaterLevel + 0.15f)
                continue;
            if (NearAnyBoulder(game, p.x, p.y, 1.8f))
                continue;
            if (IsSolidWorldItem(mix.type) && NearAnyItem(game, p.x, p.y, 1.3f))
                continue;
            if (PlaceWorldItem(game, mix.type, p.x, p.y))
                placed++;
        }
    }
}

void ResetPlayer(Player& player)
{
    // Feet rest on the ground: the center is one half height above it.
    float startY = GetTerrainHeight(0.0f, 40.0f) + PLAYER_HALF_SIZE.y;
    player.position = { 0.0f, startY, 40.0f };
    player.velocity = { 0.0f, 0.0f, 0.0f };
    player.yaw = PI;
    player.pitch = 0.0f;
    player.onGround = true;
    player.halfHeight = PLAYER_HALF_SIZE.y;
    player.sliding = false;
    player.slideSpeed = 0.0f;
    player.slideCooldown = 0.0f;
    player.slideDirX = 0.0f;
    player.slideDirZ = 0.0f;
    player.jumpCharging = false;
    player.jumpHold = 0.0f;
    player.jumpCharge = 0.0f;
    player.stamina = player.maxStamina;
    player.timeSinceSprintEnded = 0.0f;
    player.mass = 1.0f;
    player.hunger = player.maxHunger;
    player.thirst = player.maxThirst;
    player.health = player.maxHealth;
}

// Very simple heightmap terrain: flat near spawn, one small hill near center.
float GetTerrainHeight(float x, float z)
{
    return Terrain::Height(x, z);
}

void DrawTerrainMesh()
{
    Terrain::Draw();
}

// Marks every map cell within radius of a world position as explored.
static void RevealExplored(Game& game, float worldX, float worldZ, float radius)
{
    if ((int)game.explored.size() != MAP_CELLS * MAP_CELLS)
        game.explored.assign(MAP_CELLS * MAP_CELLS, 0);

    const float cellSize = Terrain::Size / (float)MAP_CELLS;
    int minCx = (int)std::floor((worldX - radius + Terrain::HalfSize) / cellSize);
    int maxCx = (int)std::floor((worldX + radius + Terrain::HalfSize) / cellSize);
    int minCz = (int)std::floor((worldZ - radius + Terrain::HalfSize) / cellSize);
    int maxCz = (int)std::floor((worldZ + radius + Terrain::HalfSize) / cellSize);
    minCx = std::max(minCx, 0);
    minCz = std::max(minCz, 0);
    maxCx = std::min(maxCx, MAP_CELLS - 1);
    maxCz = std::min(maxCz, MAP_CELLS - 1);

    for (int cz = minCz; cz <= maxCz; cz++)
    {
        float cellZ = -Terrain::HalfSize + ((float)cz + 0.5f) * cellSize;
        for (int cx = minCx; cx <= maxCx; cx++)
        {
            float cellX = -Terrain::HalfSize + ((float)cx + 0.5f) * cellSize;
            float dx = cellX - worldX;
            float dz = cellZ - worldZ;
            if (dx * dx + dz * dz <= radius * radius)
                game.explored[cz * MAP_CELLS + cx] = 1;
        }
    }
}

void ResetWorld(Game& game)
{
    ResetPlayer(game.player);
    InitInventory(game.inventory);
    game.currentWorldName.clear();
    game.friendsAllowed = false;
    game.saveToastTimer = 0.0f;
    game.mapOpen = false;
    game.craftingOpen = false;
    game.removedTrees.clear();
    game.mpWhitelist.clear();
    game.mpBanned.clear();
    game.mpWhitelistOnly = false;
    game.mpKeepOpen = true;
    game.mpPublic = true;
    game.campfires.clear();
    game.rocks.clear();
    game.sticks.clear();
    game.plants.clear();
    game.foods.clear();
    game.worldTime = Sky::StartTime;
    game.fruitFallTimer = 6.0f;
    game.bushRegrowTimer = 45.0f;
    game.warnedHunger = false;
    game.warnedThirst = false;
    game.message.clear();
    game.messageTimer = 0.0f;
    game.explored.assign(MAP_CELLS * MAP_CELLS, 0);
    RevealExplored(game, game.player.position.x, game.player.position.z, EXPLORE_RADIUS);

    const float bh = BOULDER_HALF;
    game.boulders =
    {
        { {  0.0f, GetTerrainHeight(0.0f, 0.0f) + bh,  0.0f }, { bh, bh, bh } },
        { {  3.0f, GetTerrainHeight(3.0f, 2.5f) + bh,  2.5f }, { bh, bh, bh } },
        { { -3.0f, GetTerrainHeight(-3.0f, -2.0f) + bh, -2.0f }, { bh, bh, bh } },
        { {  5.0f, GetTerrainHeight(5.0f, 0.0f) + bh,  0.0f }, { bh, bh, bh } },
        { { -5.0f, GetTerrainHeight(-5.0f, 1.5f) + bh, 1.5f }, { bh, bh, bh } },
        { {  20.0f, GetTerrainHeight(20.0f, 10.0f) + bh, 10.0f }, { bh, bh, bh } },
        { { -20.0f, GetTerrainHeight(-20.0f, -10.0f) + bh, -10.0f }, { bh, bh, bh } },
        { {  40.0f, GetTerrainHeight(40.0f, 25.0f) + bh, 25.0f }, { bh, bh, bh } },
        { { -40.0f, GetTerrainHeight(-40.0f, -25.0f) + bh, -25.0f }, { bh, bh, bh } },
        { {  45.0f, GetTerrainHeight(45.0f, 45.0f) + bh, 45.0f }, { bh, bh, bh } },
        { { -45.0f, GetTerrainHeight(-45.0f, -45.0f) + bh, -45.0f }, { bh, bh, bh } },
        { {  30.0f, GetTerrainHeight(30.0f, -35.0f) + bh, -35.0f }, { bh, bh, bh } },
        { { -30.0f, GetTerrainHeight(-30.0f, 35.0f) + bh, 35.0f }, { bh, bh, bh } },
        { {  10.0f, GetTerrainHeight(10.0f, 45.0f) + bh, 45.0f }, { bh, bh, bh } },
        { { -45.0f, GetTerrainHeight(-45.0f, 15.0f) + bh, 15.0f }, { bh, bh, bh } },
        { {  45.0f, GetTerrainHeight(45.0f, -20.0f) + bh, -20.0f }, { bh, bh, bh } },
        { { -45.0f, GetTerrainHeight(-45.0f, 20.0f) + bh, 20.0f }, { bh, bh, bh } },
        { {  15.0f, GetTerrainHeight(15.0f, -45.0f) + bh, -45.0f }, { bh, bh, bh } },
        { { -15.0f, GetTerrainHeight(-15.0f, 50.0f) + bh, 50.0f }, { bh, bh, bh } }
    };

    PopulateWorld(game);

    // Never spawn the player inside an item: clear loose items at the spawn.
    auto ClearAtSpawn = [&](std::vector<Item>& items) {
        items.erase(std::remove_if(items.begin(), items.end(), [](const Item& item) {
            return std::fabs(item.position.x) < 1.4f && std::fabs(item.position.z - 40.0f) < 1.4f;
        }), items.end());
    };
    ClearAtSpawn(game.rocks);
    ClearAtSpawn(game.sticks);
    ClearAtSpawn(game.plants);
    ClearAtSpawn(game.foods);
}

void InitGame(Game& game)
{
    game.state = GameState::MainMenu;
    game.running = true;
    game.cursorHidden = false;

    Terrain::Generate(1337u);
    ResetWorld(game);
}

enum class ItemTypeKind { Rock, Stick, Plant, Food, Boulder };

struct ItemHit
{
    bool hit = false;
    ItemTypeKind type = ItemTypeKind::Rock;
    ItemType item = ItemType::Empty; // item type for loose items
    int index = -1;
    float distance = 0.0f;
    Vector3 point = { 0.0f, 0.0f, 0.0f };
    Vector3 normal = { 0.0f, 1.0f, 0.0f };
};

static ItemHit RaycastItem(const Game& game)
{
    ItemHit result;
    float closestDistance = PICKUP_RANGE;

    Vector3 rayOrigin = { game.player.position.x, game.player.position.y + PlayerEyeHeight(game.player), game.player.position.z };
    Vector3 rayDir = {
        std::cos(game.player.pitch) * std::sin(game.player.yaw),
        std::sin(game.player.pitch),
        std::cos(game.player.pitch) * std::cos(game.player.yaw)
    };
    Ray ray = { rayOrigin, rayDir };

    auto TestItems = [&](const std::vector<Item>& items, ItemTypeKind kind) {
        for (int i = 0; i < (int)items.size(); i++)
        {
            const Item& item = items[i];
            Vector3 half = GetItemHalfExtents(item.type);
            Vector3 c = item.position;
            BoundingBox box = {
                { c.x - half.x, c.y - half.y, c.z - half.z },
                { c.x + half.x, c.y + half.y, c.z + half.z }
            };
            RayCollision collision = GetRayCollisionBox(ray, box);
            if (collision.hit && collision.distance < closestDistance)
            {
                closestDistance = collision.distance;
                result.hit = true;
                result.type = kind;
                result.item = item.type;
                result.index = i;
                result.distance = collision.distance;
                result.point = collision.point;
                result.normal = collision.normal;
            }
        }
    };
    TestItems(game.rocks, ItemTypeKind::Rock);
    TestItems(game.sticks, ItemTypeKind::Stick);
    TestItems(game.plants, ItemTypeKind::Plant);
    TestItems(game.foods, ItemTypeKind::Food);

    // Raycast against boulders and trees (so items can be placed on them, and
    // trees and bushes can be gathered).
    for (int i = 0; i < (int)game.boulders.size(); i++)
    {
        const BoxCollider& box = game.boulders[i];
        BoundingBox box3 = {
            { box.center.x - box.halfSize.x, box.center.y - box.halfSize.y, box.center.z - box.halfSize.z },
            { box.center.x + box.halfSize.x, box.center.y + box.halfSize.y, box.center.z + box.halfSize.z }
        };
        RayCollision collision = GetRayCollisionBox(ray, box3);
        if (collision.hit && collision.distance < closestDistance)
        {
            closestDistance = collision.distance;
            result.hit = true;
            result.type = ItemTypeKind::Boulder;
            result.item = ItemType::Empty;
            result.index = i;
            result.distance = collision.distance;
            result.point = collision.point;
            result.normal = collision.normal;
        }
    }

    return result;
}

struct AimHit
{
    bool hit = false;
    bool water = false;
    Vector3 point = { 0.0f, 0.0f, 0.0f };
    Vector3 normal = { 0.0f, 1.0f, 0.0f };
    float distance = 0.0f;
};

static AimHit RaycastAim(const Game& game, float maxDistance);

static const char* TreeKindName(int treeKind)
{
    switch ((TreeKind)treeKind)
    {
        case TreeKind::Pine: return "Pine Tree";
        case TreeKind::Birch: return "Birch Tree";
        case TreeKind::Apple: return "Apple Tree";
        case TreeKind::Oak:
        default: return "Oak Tree";
    }
}

// True while the player floats in lake water.
static bool PlayerInLakeWater(const Game& game)
{
    float feetY = game.player.position.y - PLAYER_HALF_SIZE.y;
    return Terrain::IsWater(game.player.position.x, game.player.position.z) &&
        feetY <= Terrain::WaterLevel + 0.05f;
}

// E key: pick up an item, pick an apple, harvest berries, or drink lake water.
static void TryPickupItem(Game& game)
{
    if (!ActionPressed(GameAction::Interact))
        return;

    bool remoteClient = game.mpConnected && !game.hostingWorld;
    ItemHit hit = RaycastItem(game);

    if (hit.hit)
    {
        // Trees: pick apples from an apple tree. Other trees are chopped.
        if (hit.type == ItemTypeKind::Boulder)
        {
            if (hit.index < 0 || hit.index >= (int)game.boulders.size())
                return;
            const BoxCollider& box = game.boulders[hit.index];
            if (!box.tree || box.treeKind != (int)TreeKind::Apple)
                return;
            if (box.fruit <= 0)
            {
                ShowGameMessage(game, "No apples left on this tree. They grow back.");
                AudioPlay(GameSound::Deny);
                return;
            }
            std::string event = "FRUIT|" + FmtCoord(box.center.x) + "|" + FmtCoord(box.center.y) + "|" + FmtCoord(box.center.z);
            if (remoteClient)
            {
                if (!InventoryHasRoom(game.inventory, 1))
                {
                    ShowGameMessage(game, "Your bag is full.");
                    return;
                }
                MultiplayerLocalEvent(game, event);
                return;
            }
            if (!TryAddItem(game.inventory, ItemType::Apple, 1))
            {
                ShowGameMessage(game, "Your bag is full.");
                AudioPlay(GameSound::Deny);
                return;
            }
            game.boulders[hit.index].fruit--;
            ShowGameMessage(game, "Picked an Apple");
            AudioPlay(GameSound::Pickup);
            MultiplayerLocalEvent(game, event);
            return;
        }

        // Berry bushes: take the berries. The bush stays and grows more later.
        if (hit.type == ItemTypeKind::Plant && hit.item == ItemType::Bush)
        {
            if (hit.index < 0 || hit.index >= (int)game.plants.size())
                return;
            if (game.plants[hit.index].variant != 0)
            {
                ShowGameMessage(game, "This bush has no berries. They grow back.");
                AudioPlay(GameSound::Deny);
                return;
            }
            Vector3 pos = game.plants[hit.index].position;
            std::string event = "BUSH|" + FmtCoord(pos.x) + "|" + FmtCoord(pos.y) + "|" + FmtCoord(pos.z);
            if (remoteClient)
            {
                if (!InventoryHasRoom(game.inventory, 1))
                {
                    ShowGameMessage(game, "Your bag is full.");
                    return;
                }
                MultiplayerLocalEvent(game, event);
                return;
            }
            if (!TryAddItem(game.inventory, ItemType::Berries, 1))
            {
                ShowGameMessage(game, "Your bag is full.");
                AudioPlay(GameSound::Deny);
                return;
            }
            game.plants[hit.index].variant = 1;
            ShowGameMessage(game, "Picked Berries");
            AudioPlay(GameSound::Pickup);
            MultiplayerLocalEvent(game, event);
            return;
        }

        // Loose items: rocks, sticks, plants and fruit on the ground.
        std::vector<Item>* list = nullptr;
        if (hit.type == ItemTypeKind::Rock) list = &game.rocks;
        else if (hit.type == ItemTypeKind::Stick) list = &game.sticks;
        else if (hit.type == ItemTypeKind::Plant) list = &game.plants;
        else if (hit.type == ItemTypeKind::Food) list = &game.foods;
        if (!list || hit.index < 0 || hit.index >= (int)list->size())
            return;
        ItemType picked = (*list)[hit.index].type;
        Vector3 pos = (*list)[hit.index].position;
        std::string event = "PICK|" + std::to_string((int)picked) + "|" + FmtCoord(pos.x) + "|" + FmtCoord(pos.y) + "|" + FmtCoord(pos.z);
        if (remoteClient)
        {
            if (!InventoryHasRoom(game.inventory, 1))
            {
                ShowGameMessage(game, "Your bag is full.");
                return;
            }
            MultiplayerLocalEvent(game, event);
            return;
        }
        if (TryAddItem(game.inventory, picked, 1))
        {
            list->erase(list->begin() + hit.index);
            AudioPlay(GameSound::Pickup);
            MultiplayerLocalEvent(game, event);
        }
        else
        {
            ShowGameMessage(game, "Your bag is full.");
        }
        return;
    }

    // Nothing in reach: drink from the lake when in the water or aiming at it.
    bool nearWater = PlayerInLakeWater(game);
    bool aimWater = false;
    if (!nearWater)
    {
        AimHit aim = RaycastAim(game, 4.5f);
        aimWater = aim.hit && aim.water;
    }
    if (nearWater || aimWater)
    {
        if (game.player.thirst >= game.player.maxThirst - 0.5f)
        {
            ShowGameMessage(game, "You are not thirsty.");
            return;
        }
        game.player.thirst = std::min(game.player.maxThirst, game.player.thirst + 28.0f);
        ShowGameMessage(game, "Drank fresh water: Thirst +28");
        AudioPlay(GameSound::Drink);
    }
}

static Vector3 PlayerEye(const Game& game)
{
    return { game.player.position.x, game.player.position.y + PlayerEyeHeight(game.player), game.player.position.z };
}

static Vector3 PlayerLookDir(const Game& game)
{
    return {
        std::cos(game.player.pitch) * std::sin(game.player.yaw),
        std::sin(game.player.pitch),
        std::cos(game.player.pitch) * std::cos(game.player.yaw)
    };
}

// Aim ray against the terrain, the water surface, boulders/trees and loose
// items. This is the base for build mode, so the ghost matches the real spot.
static AimHit RaycastAim(const Game& game, float maxDistance)
{
    AimHit best;
    best.distance = maxDistance;
    Vector3 origin = PlayerEye(game);
    Vector3 dir = PlayerLookDir(game);
    Ray ray = { origin, dir };

    auto TestBox = [&](Vector3 center, Vector3 half)
    {
        BoundingBox box = {
            { center.x - half.x, center.y - half.y, center.z - half.z },
            { center.x + half.x, center.y + half.y, center.z + half.z }
        };
        RayCollision c = GetRayCollisionBox(ray, box);
        if (c.hit && c.distance > 0.05f && c.distance < best.distance)
        {
            best.hit = true;
            best.water = false;
            best.distance = c.distance;
            best.point = c.point;
            best.normal = c.normal;
        }
    };

    for (const auto& box : game.boulders) TestBox(box.center, box.halfSize);
    for (const auto& item : game.rocks) TestBox(item.position, GetItemHalfExtents(item.type));
    for (const auto& item : game.sticks) TestBox(item.position, GetItemHalfExtents(item.type));
    for (const auto& item : game.plants) TestBox(item.position, GetItemHalfExtents(item.type));
    for (const auto& item : game.foods) TestBox(item.position, GetItemHalfExtents(item.type));

    // Walk along the ray for terrain and water.
    const float step = 0.05f;
    for (float t = 0.1f; t <= best.distance; t += step)
    {
        Vector3 p = { origin.x + dir.x * t, origin.y + dir.y * t, origin.z + dir.z * t };
        if (std::fabs(p.x) > Terrain::HalfSize || std::fabs(p.z) > Terrain::HalfSize)
            break;
        float ground = Terrain::Height(p.x, p.z);
        if (p.y <= ground)
        {
            best.hit = true;
            best.water = false;
            best.distance = t;
            best.point = p;
            best.normal = Terrain::Normal(p.x, p.z);
            break;
        }
        if (ground < Terrain::WaterLevel && p.y <= Terrain::WaterLevel)
        {
            best.hit = true;
            best.water = true;
            best.distance = t;
            best.point = { p.x, Terrain::WaterLevel, p.z };
            best.normal = { 0.0f, 1.0f, 0.0f };
            break;
        }
    }
    return best;
}

// Where a dropped item comes to rest: on the surface under the crosshair, or
// three units ahead when looking at the sky.
static Vector3 AimSpawnPosition(const Game& game, ItemType dropType, const AimHit& hit)
{
    if (hit.hit)
    {
        Vector3 half = GetItemHalfExtents(dropType);
        Vector3 offset = {
            (hit.normal.x != 0.0f) ? (half.x + 0.05f) * hit.normal.x : 0.0f,
            (hit.normal.y != 0.0f) ? (half.y + 0.05f) * hit.normal.y : 0.0f,
            (hit.normal.z != 0.0f) ? (half.z + 0.05f) * hit.normal.z : 0.0f
        };
        return { hit.point.x + offset.x, hit.point.y + offset.y, hit.point.z + offset.z };
    }

    Vector3 origin = PlayerEye(game);
    Vector3 dir = PlayerLookDir(game);
    return { origin.x + dir.x * 3.0f, origin.y + dir.y * 3.0f, origin.z + dir.z * 3.0f };
}

// Places a campfire on the ground under the crosshair target.
static std::string FmtCoord(float value)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.4f", value);
    return buf;
}

ItemType GetSelectedPlaceableType(const Game& game)
{
    ItemType type = ItemType::Empty;
    if (game.inventory.isHolding && game.inventory.heldItem.type != ItemType::Empty)
    {
        type = game.inventory.heldItem.type;
    }
    else
    {
        int slotIdx = game.inventory.selectedSlot >= 0 ? game.inventory.selectedSlot : game.inventory.selectedHotbar;
        if (slotIdx >= 0 && slotIdx < Inventory::SLOT_COUNT)
            type = game.inventory.slots[slotIdx].type;
    }
    if (type == ItemType::Pickaxe)
        type = ItemType::Empty;
    return type;
}

// The one place that decides where an item goes. Build mode draws exactly
// what this returns, and TryDropSelectedItem places exactly what this returns.
PlacementPreview ComputePlacement(const Game& game, ItemType type)
{
    PlacementPreview p;
    p.type = type;
    if (type == ItemType::Empty || type == ItemType::Pickaxe)
        return p;
    p.hasItem = true;

    AimHit hit = RaycastAim(game, PLACE_RANGE);
    Vector3 origin = PlayerEye(game);
    Vector3 dir = PlayerLookDir(game);

    // The item must stay within arm's reach of the player.
    auto InReach = [&](const Vector3& pos, float margin) -> bool {
        float dx = pos.x - game.player.position.x;
        float dz = pos.z - game.player.position.z;
        float reach = PLACE_RANGE + margin;
        return dx * dx + dz * dz <= reach * reach;
    };

    if (type == ItemType::Campfire)
    {
        if (hit.hit && hit.water)
        {
            p.reason = "Cannot place a campfire in water";
            return p;
        }
        Vector3 pos;
        if (hit.hit)
        {
            pos = { hit.point.x, hit.point.y + 0.05f, hit.point.z };
        }
        else
        {
            float x = origin.x + dir.x * 3.0f;
            float z = origin.z + dir.z * 3.0f;
            pos = { x, Terrain::Height(x, z) + 0.05f, z };
        }
        if (std::fabs(pos.x) > Terrain::Limit - 0.5f || std::fabs(pos.z) > Terrain::Limit - 0.5f)
        {
            p.reason = "Past the edge of the world";
            return p;
        }
        if (!InReach(pos, 0.5f))
        {
            p.reason = "Too far. Move closer";
            return p;
        }
        if (Terrain::Height(pos.x, pos.z) < Terrain::WaterLevel)
        {
            p.reason = "Cannot place a campfire in water";
            return p;
        }
        if (std::fabs(pos.x - game.player.position.x) < 0.75f &&
            std::fabs(pos.z - game.player.position.z) < 0.75f &&
            std::fabs(pos.y - game.player.position.y) < 1.2f)
        {
            p.reason = "Too close. Aim farther away";
            return p;
        }
        p.position = pos;
        p.valid = true;
        return p;
    }

    if (type == ItemType::Block)
    {
        Vector3 target = AimSpawnPosition(game, ItemType::Block, hit);
        if (std::fabs(target.x) > Terrain::Limit - 1.0f || std::fabs(target.z) > Terrain::Limit - 1.0f)
        {
            p.reason = "Past the edge of the world";
            return p;
        }

        // 1x1x1 cell on a 1-unit grid, so stacked blocks line up.
        Vector3 cell = { std::floor(target.x) + 0.5f, std::floor(target.y) + 0.5f, std::floor(target.z) + 0.5f };
        float ground = Terrain::Height(cell.x, cell.z);
        if (ground < Terrain::WaterLevel)
        {
            p.reason = "Cannot build in water";
            return p;
        }
        if (cell.y - 0.5f < ground - 0.6f)
            cell.y = std::floor(ground) + 0.5f;

        const Vector3 half = { 0.5f, 0.5f, 0.5f };
        auto Free = [&](const Vector3& c) -> bool
        {
            if (AABBIntersects(c, half, game.player.position, PLAYER_HALF_SIZE))
                return false;
            for (const auto& box : game.boulders)
            {
                if (AABBIntersects(c, half, box.center, box.halfSize))
                    return false;
            }
            return true;
        };

        bool found = false;
        for (int lift = 0; lift <= 2 && !found; lift++)
        {
            Vector3 candidate = { cell.x, cell.y + (float)lift, cell.z };
            if (Free(candidate))
            {
                cell = candidate;
                found = true;
            }
        }
        if (!found)
        {
            p.reason = "No room here";
            return p;
        }
        if (!InReach(cell, 0.75f))
        {
            p.reason = "Too far. Move closer";
            return p;
        }
        p.position = cell;
        p.valid = true;
        return p;
    }

    // Loose items (rocks, sticks, plants, fruit): rest on the aim surface or
    // drop ahead.
    Vector3 spawn = AimSpawnPosition(game, type, hit);
    Vector3 half = GetItemHalfExtents(type);
    auto IsValid = [&](const Vector3& pos) -> bool {
        if (std::fabs(pos.x) > Terrain::Limit - 0.25f || std::fabs(pos.z) > Terrain::Limit - 0.25f) return false;
        if (AABBIntersects(pos, half, game.player.position, PLAYER_HALF_SIZE)) return false;
        auto hits = [&](const std::vector<Item>& items) {
            for (const auto& it : items)
                if (AABBIntersects(pos, half, it.position, GetItemHalfExtents(it.type))) return true;
            return false;
        };
        if (hits(game.rocks) || hits(game.sticks) || hits(game.plants) || hits(game.foods)) return false;
        for (const auto& b : game.boulders)
            if (AABBIntersects(pos, half, b.center, b.halfSize)) return false;
        return true;
    };

    if (!IsValid(spawn))
    {
        bool found = false;
        const float step = 0.15f;
        for (int ring = 1; ring <= 8 && !found; ring++)
        {
            float r = step * ring;
            for (float dx = -r; dx <= r + 1e-3f && !found; dx += step)
            {
                for (float dz = -r; dz <= r + 1e-3f; dz += step)
                {
                    Vector3 cand = { spawn.x + dx, spawn.y, spawn.z + dz };
                    if (IsValid(cand)) { spawn = cand; found = true; break; }
                }
            }
        }
        if (!found)
        {
            p.reason = "No room to drop here";
            return p;
        }
    }
    if (!InReach(spawn, 0.5f))
    {
        p.reason = "Too far. Move closer";
        return p;
    }
    p.position = spawn;
    p.valid = true;
    return p;
}

void TryDropSelectedItem(Game& game)
{
    if (!ActionPressed(GameAction::UseItem))
        return;

    int slotIdx = game.inventory.selectedSlot >= 0 ? game.inventory.selectedSlot : game.inventory.selectedHotbar;
    if ((slotIdx < 0 || slotIdx >= Inventory::SLOT_COUNT) && !game.inventory.isHolding)
        return;

    ItemType type;
    int count;
    if (game.inventory.isHolding)
    {
        type = game.inventory.heldItem.type;
        count = game.inventory.heldItem.count;
    }
    else
    {
        ItemStack& slot = game.inventory.slots[slotIdx];
        type = slot.type;
        count = slot.count;
    }
    if (type == ItemType::Empty || count <= 0)
        return;
    if (type == ItemType::Pickaxe)
        return; // Tools stay in the bag.

    PlacementPreview plan = ComputePlacement(game, type);
    if (!plan.valid)
    {
        if (plan.reason && plan.reason[0])
        {
            ShowGameMessage(game, plan.reason);
            AudioPlay(GameSound::Deny);
        }
        return;
    }

    // Takes one item from the held stack or from the selected slot.
    auto ConsumeOne = [&]() {
        if (game.inventory.isHolding)
        {
            game.inventory.heldItem.count--;
            if (game.inventory.heldItem.count <= 0)
            {
                game.inventory.heldItem.type = ItemType::Empty;
                game.inventory.heldItem.count = 0;
                game.inventory.isHolding = false;
            }
        }
        else
        {
            slotIdx = game.inventory.selectedSlot >= 0 ? game.inventory.selectedSlot : game.inventory.selectedHotbar;
            ItemStack& slot = game.inventory.slots[slotIdx];
            slot.count--;
            if (slot.count <= 0)
            {
                slot.type = ItemType::Empty;
                slot.count = 0;
            }
        }
    };

    // A player in a joined world asks the host. The host applies the event and
    // sends it to everyone (including the sender), so nothing is placed twice.
    bool remoteClient = game.mpConnected && !game.hostingWorld;
    Vector3 pos = plan.position;

    if (type == ItemType::Campfire)
    {
        ConsumeOne();
        if (!remoteClient)
        {
            Item fire;
            fire.type = ItemType::Campfire;
            fire.position = pos;
            fire.velocity = { 0.0f, 0.0f, 0.0f };
            fire.mass = 1.0f;
            fire.onGround = true;
            game.campfires.push_back(fire);
            ShowGameMessage(game, "Campfire placed");
            AudioPlay(GameSound::Place);
        }
        MultiplayerLocalEvent(game, "PLACE|4|" + FmtCoord(pos.x) + "|" + FmtCoord(pos.y) + "|" + FmtCoord(pos.z));
        return;
    }
    if (type == ItemType::Block)
    {
        ConsumeOne();
        if (!remoteClient)
        {
            BoxCollider block;
            block.center = pos;
            block.halfSize = { 0.5f, 0.5f, 0.5f };
            block.placed = true;
            game.boulders.push_back(block);
            ShowGameMessage(game, "Stone block placed");
            AudioPlay(GameSound::Place);
        }
        MultiplayerLocalEvent(game, "PLACE|6|" + FmtCoord(pos.x) + "|" + FmtCoord(pos.y) + "|" + FmtCoord(pos.z));
        return;
    }

    // Loose world items: rocks, sticks, plants and fruit. The item type number
    // is sent as the kind, so every kind keeps its exact type in multiplayer.
    ItemFamily family = GetItemFamily(type);
    if (family != ItemFamily::Rock && family != ItemFamily::Stick &&
        family != ItemFamily::Plant && family != ItemFamily::Food)
        return;
    int kind = (int)type;

    ConsumeOne();
    if (!remoteClient)
    {
        Item item;
        item.type = type;
        item.position = pos;
        item.velocity = { 0.0f, 0.0f, 0.0f };
        item.mass = GetItemMass(type);
        item.onGround = false;
        if (family == ItemFamily::Rock) game.rocks.push_back(item);
        else if (family == ItemFamily::Stick) game.sticks.push_back(item);
        else if (family == ItemFamily::Plant) game.plants.push_back(item);
        else game.foods.push_back(item);
        AudioPlay(GameSound::Place);
    }
    MultiplayerLocalEvent(game, "DROP|" + std::to_string(kind) + "|" + FmtCoord(pos.x) + "|" + FmtCoord(pos.y) + "|" + FmtCoord(pos.z));
}

static void UpdateItemPhysics(Item& item, const std::vector<BoxCollider>& boxes, std::vector<Item>& allRocks, std::vector<Item>& allSticks, std::vector<Item>& allPlants, std::vector<Item>& allFoods, float dt)
{
    // Apply gravity
    ApplyGravity(item.position, item.velocity, item.mass, dt);

    Vector3 half = GetItemHalfExtents(item.type);

    // Horizontal integration + friction
    item.position.x += item.velocity.x * dt;
    item.position.z += item.velocity.z * dt;
    // Friction is applied per second (0.95 per 60 Hz frame), not once per
    // rendered frame, so sliding distance does not depend on the frame rate.
    float friction = powf(0.95f, dt * 60.0f);
    item.velocity.x *= friction;
    item.velocity.z *= friction;
    if (fabs(item.velocity.x) < 0.001f) item.velocity.x = 0.0f;
    if (fabs(item.velocity.z) < 0.001f) item.velocity.z = 0.0f;

    // Floor (terrain)
    float terrainY = GetTerrainHeight(item.position.x, item.position.z);
    if (item.position.y - half.y <= terrainY)
    {
        item.position.y = terrainY + half.y;
        item.velocity.y = 0.0f;
        item.onGround = true;
    }
    else
    {
        item.onGround = false;
    }

    // Boulder collisions: resolve along the axis of minimum penetration so the
    // item rests ON TOP instead of embedding or falling through.
    for (const auto& box : boxes)
    {
        if (!AABBIntersects(item.position, half, box.center, box.halfSize))
            continue;

        float ox = (half.x + box.halfSize.x) - fabs(item.position.x - box.center.x);
        float oy = (half.y + box.halfSize.y) - fabs(item.position.y - box.center.y);
        float oz = (half.z + box.halfSize.z) - fabs(item.position.z - box.center.z);

        if (oy <= ox && oy <= oz)
        {
            if (item.position.y >= box.center.y) item.position.y += oy; // resting on top
            else item.position.y -= oy;                                // hit from below
            item.velocity.y = 0.0f;
            item.onGround = true;
        }
        else if (ox <= oz)
        {
            item.position.x += (item.position.x >= box.center.x) ? ox : -ox;
            item.velocity.x = 0.0f;
        }
        else
        {
            item.position.z += (item.position.z >= box.center.z) ? oz : -oz;
            item.velocity.z = 0.0f;
        }
        break;
    }

    // Rest on top of other items (vertical only)
    auto RestOnTop = [&](const std::vector<Item>& others) {
        for (const auto& other : others)
        {
            if (&other == &item) continue;
            Vector3 oHalf = GetItemHalfExtents(other.type);
            float otherTop = other.position.y + oHalf.y;
            float ib = item.position.y - half.y;
            if (fabs(item.position.x - other.position.x) < (half.x + oHalf.x) &&
                fabs(item.position.z - other.position.z) < (half.z + oHalf.z) &&
                ib <= otherTop + 0.05f && ib >= otherTop - 0.05f)
            {
                item.position.y = otherTop + half.y;
                item.velocity.y = 0.0f;
                item.onGround = true;
            }
        }
    };
    RestOnTop(allRocks);
    RestOnTop(allSticks);
    RestOnTop(allPlants);
    RestOnTop(allFoods);

    // Horizontal item-to-item separation. Only when the items actually overlap
    // vertically - an item resting on top of another must NOT be pushed off.
    auto Separate = [&](std::vector<Item>& others) {
        for (auto& other : others)
        {
            if (&other == &item) continue;
            Vector3 oHalf = GetItemHalfExtents(other.type);
            float vertOverlap = (half.y + oHalf.y) - fabs(item.position.y - other.position.y);
            if (vertOverlap <= 0.1f) continue; // resting on top / not overlapping
            float dx = item.position.x - other.position.x;
            float dz = item.position.z - other.position.z;
            float overlapX = (half.x + oHalf.x) - fabs(dx);
            float overlapZ = (half.z + oHalf.z) - fabs(dz);
            if (overlapX > 0 && overlapZ > 0)
            {
                if (overlapX < overlapZ)
                {
                    float pushDir = (dx > 0) ? 1.0f : -1.0f;
                    item.position.x += pushDir * overlapX; // only move the item being placed
                }
                else
                {
                    float pushDir = (dz > 0) ? 1.0f : -1.0f;
                    item.position.z += pushDir * overlapZ; // only move the item being placed
                }
            }
        }
    };
    Separate(allRocks);
    Separate(allSticks);
    Separate(allPlants);
    Separate(allFoods);
}

// Survival: hunger and thirst slowly fall. Empty stats hurt the player;
// good stats and a nearby campfire heal.
static void UpdateSurvival(Game& game, float dt)
{
    Player& p = game.player;
    p.hunger = std::max(0.0f, p.hunger - 0.18f * dt);
    p.thirst = std::max(0.0f, p.thirst - 0.28f * dt);

    if (!game.warnedHunger && p.hunger <= 25.0f)
    {
        game.warnedHunger = true;
        ShowGameMessage(game, "You are hungry. Eat fruit or berries.");
    }
    if (!game.warnedThirst && p.thirst <= 25.0f)
    {
        game.warnedThirst = true;
        ShowGameMessage(game, "You are thirsty. Drink from a lake.");
    }

    bool nearFire = false;
    for (const auto& fire : game.campfires)
    {
        float dx = fire.position.x - p.position.x;
        float dz = fire.position.z - p.position.z;
        if (dx * dx + dz * dz < 16.0f && std::fabs(fire.position.y - p.position.y) < 3.0f)
        {
            nearFire = true;
            break;
        }
    }

    float damage = 0.0f;
    if (p.hunger <= 0.0f) damage += 1.2f;
    if (p.thirst <= 0.0f) damage += 1.6f;
    if (damage > 0.0f)
        p.health = std::max(0.0f, p.health - damage * dt);
    else if (p.hunger > 50.0f && p.thirst > 50.0f && p.health < p.maxHealth)
        p.health = std::min(p.maxHealth, p.health + (nearFire ? 2.0f : 0.8f) * dt);

    if (p.health <= 0.0f)
    {
        // Fainted: wake up at the spawn point with a little health back.
        ResetPlayer(p);
        p.health = 40.0f;
        p.hunger = 40.0f;
        p.thirst = 40.0f;
        game.warnedHunger = false;
        game.warnedThirst = false;
        ShowGameMessage(game, "You fainted. You wake up at the camp.");
        AudioPlay(GameSound::Hurt);
    }
}

static void TryEatSelected(Game& game)
{
    if (!ActionPressed(GameAction::Eat))
        return;
    if (game.inventory.storageOpen || game.inventory.isHolding)
        return;
    int slotIdx = game.inventory.selectedSlot >= 0 ? game.inventory.selectedSlot : game.inventory.selectedHotbar;
    if (slotIdx < 0 || slotIdx >= Inventory::SLOT_COUNT)
        return;
    ItemStack& slot = game.inventory.slots[slotIdx];
    if (!IsEdibleItem(slot.type) || slot.count <= 0)
    {
        ShowGameMessage(game, "Select an apple, berries or herb to eat.");
        return;
    }

    Player& p = game.player;
    char notice[96];
    if (slot.type == ItemType::Apple)
    {
        p.hunger = std::min(p.maxHunger, p.hunger + 18.0f);
        p.thirst = std::min(p.maxThirst, p.thirst + 8.0f);
        std::snprintf(notice, sizeof(notice), "Ate an Apple: Hunger +18, Thirst +8");
    }
    else if (slot.type == ItemType::Berries)
    {
        p.hunger = std::min(p.maxHunger, p.hunger + 10.0f);
        p.thirst = std::min(p.maxThirst, p.thirst + 3.0f);
        std::snprintf(notice, sizeof(notice), "Ate Berries: Hunger +10");
    }
    else
    {
        p.health = std::min(p.maxHealth, p.health + 15.0f);
        std::snprintf(notice, sizeof(notice), "Ate a Healing Herb: Health +15");
    }
    slot.count--;
    if (slot.count <= 0)
    {
        slot.type = ItemType::Empty;
        slot.count = 0;
    }
    ShowGameMessage(game, notice);
    AudioPlay(GameSound::Eat);
}

// Apples fall from apple trees now and then. Only the host (or a solo player)
// rolls the dice and tells the other players, so everyone sees the same fruit.
static void UpdateFruitFalls(Game& game, float dt)
{
    if (game.mpConnected && !game.hostingWorld)
        return;
    game.fruitFallTimer -= dt;
    if (game.fruitFallTimer > 0.0f)
        return;
    game.fruitFallTimer = 5.0f + (float)(rand() % 600) / 100.0f; // 5 .. 11 s

    // Collect apple trees that still have apples near the local player.
    std::vector<int> candidates;
    for (int i = 0; i < (int)game.boulders.size(); i++)
    {
        const BoxCollider& box = game.boulders[i];
        if (!box.tree || box.treeKind != (int)TreeKind::Apple || box.fruit <= 0)
            continue;
        float dx = box.center.x - game.player.position.x;
        float dz = box.center.z - game.player.position.z;
        if (dx * dx + dz * dz < 60.0f * 60.0f)
            candidates.push_back(i);
    }
    if (candidates.empty())
        return;
    int pick = candidates[rand() % candidates.size()];
    Vector3 base = game.boulders[pick].center;
    float baseY = base.y - game.boulders[pick].halfSize.y;
    float ox = ((float)(rand() % 200) / 100.0f - 1.0f) * 1.1f;
    float oz = ((float)(rand() % 200) / 100.0f - 1.0f) * 1.1f;
    Vector3 pos = { base.x + ox, baseY + 3.6f, base.z + oz };
    Vector3 vel = { ((float)(rand() % 100) / 100.0f - 0.5f) * 0.9f, 0.0f, ((float)(rand() % 100) / 100.0f - 0.5f) * 0.9f };

    Item apple;
    apple.type = ItemType::Apple;
    apple.position = pos;
    apple.velocity = vel;
    apple.mass = GetItemMass(ItemType::Apple);
    apple.onGround = false;
    game.foods.push_back(apple);

    MultiplayerLocalEvent(game, "DROP|" + std::to_string((int)ItemType::Apple) + "|" + FmtCoord(pos.x) + "|" + FmtCoord(pos.y) + "|" + FmtCoord(pos.z));
}

// Picked berry bushes grow their berries back after a while. The host owns
// the bushes and tells everyone when they grow back.
static void UpdateBushRegrow(Game& game, float dt)
{
    if (game.mpConnected && !game.hostingWorld)
        return;
    game.bushRegrowTimer -= dt;
    if (game.bushRegrowTimer > 0.0f)
        return;
    game.bushRegrowTimer = 45.0f;
    bool changed = false;
    for (auto& plant : game.plants)
    {
        if (plant.type == ItemType::Bush && plant.variant != 0)
        {
            plant.variant = 0;
            changed = true;
        }
    }
    if (changed)
        MultiplayerLocalEvent(game, "BUSHGROW");
}

void UpdateGameplay(Game& game, int screenWidth, int screenHeight)
{
    float dt = GetFrameTime();

    // Real time passes in the world: one full day takes 33 real minutes.
    game.worldTime += (double)dt;

    // Lock camera when inventory is active (storage open)
    bool lockCamera = game.inventory.storageOpen || game.inventory.isHolding;
    UpdatePlayerMovement(game.player, game.boulders, game.rocks, game.sticks, game.plants, lockCamera);
    RevealExplored(game, game.player.position.x, game.player.position.z, EXPLORE_RADIUS);
    UpdateInventoryInput(game.inventory, screenWidth, screenHeight);
    UpdateSelectedItemInput(game.inventory);
    UpdateSurvival(game, dt);
    TryPickupItem(game);
    TryEatSelected(game);
    if (ActionPressed(GameAction::BuildPreview))
    {
        game.inventory.showDropPreview = !game.inventory.showDropPreview;
        AudioPlay(GameSound::Click);
    }
    TryDropSelectedItem(game);

    if (game.messageTimer > 0.0f)
    {
        game.messageTimer -= dt;
        if (game.messageTimer < 0.0f) game.messageTimer = 0.0f;
    }

    // Stone pickaxe: break a boulder or chop a tree with the break control.
    if (!game.inventory.storageOpen && !game.inventory.isHolding && ActionPressed(GameAction::BreakItem))
    {
        int slotIdx = game.inventory.selectedSlot >= 0 ? game.inventory.selectedSlot : game.inventory.selectedHotbar;
        if (slotIdx >= 0 && game.inventory.slots[slotIdx].type == ItemType::Pickaxe)
        {
            ItemHit hit = RaycastItem(game);
            if (hit.hit && hit.type == ItemTypeKind::Boulder && hit.index >= 0 && hit.index < (int)game.boulders.size())
            {
                BoxCollider target = game.boulders[hit.index];
                bool isTree = target.tree;
                std::string event = "BREAK|" + FmtCoord(target.center.x) + "|" + FmtCoord(target.center.y) + "|" + FmtCoord(target.center.z);
                bool remoteClient = game.mpConnected && !game.hostingWorld;
                if (remoteClient)
                {
                    // The host removes the block and the event gives this player the reward.
                    if (!InventoryHasRoom(game.inventory, 2))
                    {
                        ShowGameMessage(game, "Your bag is full.");
                        return;
                    }
                    MultiplayerLocalEvent(game, event);
                    return;
                }
                if (InventoryHasRoom(game.inventory, 2))
                {
                    if (isTree)
                    {
                        TryAddItem(game.inventory, ItemType::Branch, 1);
                        TryAddItem(game.inventory, ItemType::Stick, 1);
                    }
                    else
                    {
                        TryAddRock(game.inventory, 2);
                    }
                    game.boulders.erase(game.boulders.begin() + hit.index);
                    if (isTree)
                    {
                        game.removedTrees.push_back(target.center);
                        ShowGameMessage(game, "Tree chopped: +1 Branch, +1 Stick");
                        AudioPlay(GameSound::Chop);
                    }
                    else
                    {
                        ShowGameMessage(game, "Boulder broken: +2 Rocks");
                        AudioPlay(GameSound::Break);
                    }
                    MultiplayerLocalEvent(game, event);
                }
                else
                {
                    ShowGameMessage(game, "Your bag is full.");
                }
            }
            else
            {
                ShowGameMessage(game, "Look at a boulder or tree to break it.");
            }
        }
    }

    // Fruit falls from apple trees; berry bushes grow back.
    UpdateFruitFalls(game, dt);
    UpdateBushRegrow(game, dt);

    // Update item physics (gravity and collision)
    for (auto& rock : game.rocks)
        UpdateItemPhysics(rock, game.boulders, game.rocks, game.sticks, game.plants, game.foods, dt);
    for (auto& stick : game.sticks)
        UpdateItemPhysics(stick, game.boulders, game.rocks, game.sticks, game.plants, game.foods, dt);
    for (auto& plant : game.plants)
        UpdateItemPhysics(plant, game.boulders, game.rocks, game.sticks, game.plants, game.foods, dt);
    for (auto& food : game.foods)
        UpdateItemPhysics(food, game.boulders, game.rocks, game.sticks, game.plants, game.foods, dt);
}

static void DrawPlayerModel(const Player& player)
{
    // The model gets shorter and a little wider when the player crouches or slides.
    float height = player.halfHeight * 2.0f;
    float width = PLAYER_MODEL_WIDTH + (STAND_MODEL_HALF_HEIGHT - player.halfHeight) * 0.5f;
    Vector3 bodyPos = { player.position.x, player.position.y, player.position.z };
    DrawCube(bodyPos, width, height, width, Color{ 70, 120, 220, 255 });
    DrawCubeWires(bodyPos, width, height, width, BLUE);
}

static void DrawRockItem(const Item& item)
{
    Vector3 p = item.position;
    if (item.type == ItemType::Flint)
    {
        // Dark flint with a sharp lighter shard on top.
        DrawCube(p, 0.62f, 0.5f, 0.62f, Color{ 72, 78, 92, 255 });
        DrawCubeWires(p, 0.62f, 0.5f, 0.62f, Color{ 38, 42, 52, 255 });
        DrawCube({ p.x + 0.05f, p.y + 0.32f, p.z - 0.03f }, 0.28f, 0.22f, 0.28f, Color{ 110, 118, 136, 255 });
    }
    else if (item.type == ItemType::MossRock)
    {
        // Grey rock with a green mossy top.
        DrawCube(p, 0.8f, 0.72f, 0.8f, Color{ 128, 126, 118, 255 });
        DrawCubeWires(p, 0.8f, 0.72f, 0.8f, Color{ 74, 72, 66, 255 });
        DrawCube({ p.x - 0.06f, p.y + 0.34f, p.z + 0.05f }, 0.55f, 0.16f, 0.5f, Color{ 84, 140, 70, 255 });
    }
    else
    {
        // Plain rock: a main block with a lighter chunk on the side.
        DrawCube(p, ROCK_SIZE * 0.92f, ROCK_SIZE * 0.8f, ROCK_SIZE * 0.92f, Color{ 140, 140, 142, 255 });
        DrawCubeWires(p, ROCK_SIZE * 0.92f, ROCK_SIZE * 0.8f, ROCK_SIZE * 0.92f, Color{ 88, 88, 92, 255 });
        DrawCube({ p.x + 0.14f, p.y + 0.3f, p.z - 0.1f }, 0.4f, 0.3f, 0.4f, Color{ 166, 166, 168, 255 });
    }
}

// A round limb lying on the ground, from one end to the other.
static void DrawLimb(Vector3 center, float halfLen, float radius, float yaw, Color color)
{
    Vector3 dir = { std::cos(yaw), 0.0f, std::sin(yaw) };
    Vector3 a = { center.x - dir.x * halfLen, center.y, center.z - dir.z * halfLen };
    Vector3 b = { center.x + dir.x * halfLen, center.y, center.z + dir.z * halfLen };
    DrawCylinderEx(a, b, radius, radius * 0.9f, 8, color);
}

static void DrawStickItem(const Item& item)
{
    Vector3 p = item.position;
    if (item.type == ItemType::Twig)
    {
        // Small thin twig with a forked tip.
        DrawLimb(p, 0.20f, 0.055f, 0.5f, Color{ 150, 92, 48, 255 });
        DrawLimb({ p.x + 0.16f, p.y, p.z + 0.13f }, 0.08f, 0.035f, 1.2f, Color{ 132, 80, 42, 255 });
    }
    else if (item.type == ItemType::Branch)
    {
        // Thick branch with a side limb and a few leaves.
        DrawLimb(p, 0.58f, 0.11f, 0.4f, Color{ 139, 69, 19, 255 });
        DrawLimb({ p.x + 0.1f, p.y, p.z - 0.22f }, 0.2f, 0.06f, 1.7f, Color{ 124, 82, 44, 255 });
        DrawCube({ p.x - 0.5f, p.y + 0.12f, p.z - 0.22f }, 0.2f, 0.12f, 0.2f, Color{ 52, 132, 60, 255 });
    }
    else
    {
        DrawLimb(p, 0.4f, 0.085f, 0.3f, Color{ 139, 69, 19, 255 });
        DrawCube({ p.x + 0.38f, p.y + 0.02f, p.z + 0.12f }, 0.1f, 0.1f, 0.1f, Color{ 110, 76, 46, 255 });
    }
}

static void DrawPlantItem(const Item& item)
{
    Vector3 p = item.position;
    if (item.type == ItemType::Fern)
    {
        // A low rosette of five long fronds.
        Color leaf = Color{ 36, 122, 62, 255 };
        const float angles[5] = { 0.0f, 1.26f, 2.51f, 3.77f, 5.03f };
        for (int i = 0; i < 5; i++)
        {
            Vector3 d = { std::cos(angles[i]) * 0.24f, 0.0f, std::sin(angles[i]) * 0.24f };
            DrawCube({ p.x + d.x, p.y - 0.05f, p.z + d.z }, 0.42f, 0.08f, 0.12f, leaf);
        }
        DrawCube({ p.x, p.y + 0.06f, p.z }, 0.12f, 0.28f, 0.12f, Color{ 70, 110, 50, 255 });
    }
    else if (item.type == ItemType::Flower)
    {
        DrawCube({ p.x, p.y - 0.08f, p.z }, 0.07f, 0.36f, 0.07f, Color{ 60, 130, 56, 255 });
        DrawCube({ p.x, p.y + 0.14f, p.z }, 0.26f, 0.14f, 0.26f, Color{ 236, 120, 172, 255 });
        DrawCube({ p.x, p.y + 0.19f, p.z }, 0.1f, 0.1f, 0.1f, Color{ 250, 214, 90, 255 });
    }
    else if (item.type == ItemType::Herb)
    {
        // Bright green herb with light tips.
        DrawCube({ p.x, p.y - 0.02f, p.z }, 0.5f, 0.26f, 0.5f, Color{ 92, 168, 72, 255 });
        DrawCube({ p.x + 0.16f, p.y + 0.12f, p.z + 0.1f }, 0.18f, 0.16f, 0.18f, Color{ 130, 200, 92, 255 });
        DrawCube({ p.x - 0.14f, p.y + 0.1f, p.z - 0.12f }, 0.16f, 0.14f, 0.16f, Color{ 70, 140, 60, 255 });
    }
    else if (item.type == ItemType::Bush)
    {
        // Rounded berry bush. Red berries show while it has fruit.
        DrawCube({ p.x, p.y, p.z }, 1.0f, 0.8f, 1.0f, Color{ 34, 104, 48, 255 });
        DrawCubeWires({ p.x, p.y, p.z }, 1.0f, 0.8f, 1.0f, Color{ 20, 70, 32, 255 });
        DrawCube({ p.x + 0.12f, p.y + 0.38f, p.z - 0.08f }, 0.6f, 0.28f, 0.6f, Color{ 44, 124, 58, 255 });
        if (item.variant == 0)
        {
            Color berry = Color{ 190, 36, 74, 255 };
            DrawCube({ p.x + 0.3f, p.y + 0.16f, p.z + 0.3f }, 0.14f, 0.14f, 0.14f, berry);
            DrawCube({ p.x - 0.32f, p.y + 0.2f, p.z + 0.2f }, 0.14f, 0.14f, 0.14f, berry);
            DrawCube({ p.x - 0.12f, p.y + 0.38f, p.z - 0.28f }, 0.14f, 0.14f, 0.14f, berry);
            DrawCube({ p.x + 0.22f, p.y - 0.1f, p.z - 0.34f }, 0.14f, 0.14f, 0.14f, berry);
        }
    }
    else
    {
        Vector3 stemPos = { p.x, p.y - PLANT_SIZE / 4.0f, p.z };
        Vector3 leafPos = { p.x, p.y + PLANT_SIZE / 4.0f, p.z };
        DrawCube(stemPos, 0.15f, PLANT_SIZE / 2.0f, 0.15f, Color{ 101, 67, 33, 255 });
        DrawCube(leafPos, 0.6f, 0.6f, 0.6f, Color{ 34, 139, 34, 255 });
        DrawCubeWires(leafPos, 0.6f, 0.6f, 0.6f, DARKGREEN);
        DrawCube({ p.x + 0.24f, p.y - 0.12f, p.z + 0.12f }, 0.36f, 0.14f, 0.36f, Color{ 48, 160, 60, 255 });
    }
}

static void DrawFoodItem(const Item& item)
{
    Vector3 p = item.position;
    if (item.type == ItemType::Apple)
    {
        DrawCube(p, 0.3f, 0.28f, 0.3f, Color{ 206, 44, 48, 255 });
        DrawCubeWires(p, 0.3f, 0.28f, 0.3f, Color{ 130, 24, 28, 255 });
        DrawCube({ p.x, p.y + 0.2f, p.z }, 0.05f, 0.12f, 0.05f, Color{ 96, 64, 32, 255 });
        DrawCube({ p.x + 0.1f, p.y + 0.17f, p.z }, 0.12f, 0.05f, 0.08f, Color{ 62, 150, 70, 255 });
    }
    else
    {
        // A small cluster of berries.
        DrawCube({ p.x - 0.08f, p.y, p.z }, 0.16f, 0.14f, 0.16f, Color{ 140, 36, 120, 255 });
        DrawCube({ p.x + 0.08f, p.y, p.z + 0.05f }, 0.16f, 0.14f, 0.16f, Color{ 180, 46, 96, 255 });
        DrawCube({ p.x, p.y, p.z - 0.1f }, 0.16f, 0.14f, 0.16f, Color{ 120, 30, 140, 255 });
    }
}

static void DrawCampfire(const Item& fire)
{
    Vector3 p = fire.position;
    Color log = Color{ 110, 70, 35, 255 };
    DrawCube({ p.x, p.y + 0.05f, p.z }, 0.9f, 0.14f, 0.14f, log);
    DrawCube({ p.x, p.y + 0.12f, p.z }, 0.14f, 0.14f, 0.9f, log);

    float flicker = 0.85f + 0.15f * std::sin((float)GetTime() * 11.0f + p.x * 1.7f + p.z);
    float flameH = 0.6f * flicker;
    DrawCube({ p.x, p.y + 0.2f + flameH * 0.5f, p.z }, 0.34f, flameH, 0.34f, Color{ 255, 150, 40, 255 });
    DrawCube({ p.x, p.y + 0.28f + flameH * 0.5f, p.z }, 0.18f, flameH * 0.7f, 0.18f, Color{ 255, 228, 120, 255 });

    // Soft warm glow around the fire.
    BeginBlendMode(BLEND_ALPHA);
    DrawSphere({ p.x, p.y + 0.5f, p.z }, 2.0f, Color{ 255, 165, 70, 34 });
    EndBlendMode();
}

static void DrawTree(const BoxCollider& tree)
{
    float baseY = tree.center.y - tree.halfSize.y;
    float x = tree.center.x;
    float z = tree.center.z;
    TreeKind kind = (TreeKind)tree.treeKind;

    if (kind == TreeKind::Pine)
    {
        // Tall trunk with three narrowing dark-green needle layers.
        DrawCylinderEx({ x, baseY, z }, { x, baseY + 3.4f, z }, 0.24f, 0.14f, 8, Color{ 96, 62, 38, 255 });
        DrawCube({ x, baseY + 2.3f, z }, 2.3f, 1.0f, 2.3f, Color{ 22, 88, 52, 255 });
        DrawCube({ x, baseY + 3.3f, z }, 1.8f, 0.9f, 1.8f, Color{ 28, 104, 60, 255 });
        DrawCube({ x, baseY + 4.2f, z }, 1.2f, 0.9f, 1.2f, Color{ 34, 120, 68, 255 });
        DrawCube({ x, baseY + 4.95f, z }, 0.6f, 0.6f, 0.6f, Color{ 40, 136, 76, 255 });
        return;
    }
    if (kind == TreeKind::Birch)
    {
        // White trunk with dark bark marks and a light canopy.
        DrawCube({ x, baseY + 1.6f, z }, 0.42f, 3.2f, 0.42f, Color{ 228, 224, 214, 255 });
        DrawCubeWires({ x, baseY + 1.6f, z }, 0.42f, 3.2f, 0.42f, Color{ 150, 146, 136, 255 });
        DrawCube({ x - 0.2f, baseY + 0.7f, z }, 0.06f, 0.16f, 0.3f, Color{ 44, 44, 44, 255 });
        DrawCube({ x + 0.2f, baseY + 1.5f, z }, 0.06f, 0.14f, 0.3f, Color{ 44, 44, 44, 255 });
        DrawCube({ x, baseY + 2.3f, z + 0.2f }, 0.3f, 0.14f, 0.06f, Color{ 44, 44, 44, 255 });
        DrawCube({ x, baseY + 3.8f, z }, 2.2f, 1.5f, 2.2f, Color{ 112, 158, 62, 255 });
        DrawCubeWires({ x, baseY + 3.8f, z }, 2.2f, 1.5f, 2.2f, Color{ 70, 108, 40, 255 });
        DrawCube({ x + 0.2f, baseY + 4.75f, z - 0.1f }, 1.3f, 0.9f, 1.3f, Color{ 134, 178, 74, 255 });
        return;
    }
    // Oak and apple tree share a trunk, a root flare and a layered canopy.
    DrawCube({ x, baseY + 1.6f, z }, 0.56f, 3.2f, 0.56f, Color{ 112, 76, 46, 255 });
    DrawCubeWires({ x, baseY + 1.6f, z }, 0.56f, 3.2f, 0.56f, Color{ 70, 46, 26, 255 });
    DrawCube({ x, baseY + 0.15f, z }, 0.8f, 0.3f, 0.8f, Color{ 100, 68, 40, 255 });
    DrawCube({ x, baseY + 3.9f, z }, 2.5f, 1.6f, 2.5f, Color{ 42, 122, 56, 255 });
    DrawCubeWires({ x, baseY + 3.9f, z }, 2.5f, 1.6f, 2.5f, Color{ 24, 82, 38, 255 });
    DrawCube({ x + 0.1f, baseY + 4.95f, z - 0.1f }, 1.6f, 1.1f, 1.6f, Color{ 56, 148, 68, 255 });
    DrawCube({ x - 0.75f, baseY + 4.3f, z + 0.4f }, 0.9f, 0.8f, 0.9f, Color{ 50, 138, 62, 255 });

    if (kind == TreeKind::Apple)
    {
        // Red apples on the canopy show how many are left to pick.
        int shown = tree.fruit;
        if (shown > 4) shown = 4;
        const Vector3 spots[4] = {
            { x + 1.3f, baseY + 3.8f, z + 0.5f }, { x - 1.3f, baseY + 4.1f, z - 0.3f },
            { x + 0.3f, baseY + 3.4f, z - 1.3f }, { x - 0.4f, baseY + 4.6f, z + 1.3f }
        };
        for (int i = 0; i < shown; i++)
            DrawCube(spots[i], 0.26f, 0.26f, 0.26f, Color{ 206, 44, 48, 255 });
    }
}

// ---- Sun shadows ----------------------------------------------------------
// Everything solid casts a dark shape on the ground away from the sun. A low
// sun makes long shadows, a high sun makes short ones, and at night there are
// none. Each corner follows the terrain height, so shadows lie on hills.

struct ShadowSun
{
    float dirX;    // unit direction of the shadow on the ground
    float dirZ;
    float length;  // ground offset for each unit of caster height
    Color color;   // shadow colour; color.a is the opacity at the darkest part
};

static bool SetupSunShadow(Vector3 sunDir, float strength, ShadowSun& out)
{
    if (strength < 0.03f || sunDir.y <= 0.02f)
        return false;
    float invY = 1.0f / std::max(sunDir.y, 0.25f);
    float ox = -sunDir.x * invY;
    float oz = -sunDir.z * invY;
    float len = std::sqrt(ox * ox + oz * oz);
    if (len > 2.4f)
    {
        float scale = 2.4f / len;
        ox *= scale;
        oz *= scale;
        len = 2.4f;
    }
    if (len < 0.05f)
    {
        ox = 0.0f;
        oz = 0.05f;
        len = 0.05f;
    }
    out.dirX = ox / len;
    out.dirZ = oz / len;
    out.length = len;
    // A high sun makes short, dark shadows. A low sun makes long, lighter
    // shadows that fade out softly.
    float high = std::clamp((sunDir.y - 0.15f) / 0.75f, 0.0f, 1.0f);
    int alpha = (int)(118.0f * std::clamp(strength, 0.0f, 1.0f) * (0.62f + 0.38f * high));
    if (alpha > 255) alpha = 255;
    out.color = Color{ 10, 14, 30, (unsigned char)alpha };
    return true;
}

// Writes one shadow corner. "fade" scales the opacity there: 1 is the full
// shadow, 0 is fully transparent. Faded corners give the shadow a soft edge.
static void ShadowVertex(float x, float z, Color color, float fade)
{
    float y = Terrain::SurfaceHeight(x, z);
    if (y < Terrain::WaterLevel) y = Terrain::WaterLevel;
    y += 0.04f; // sits just above the drawn ground, so it never sinks in
    int alpha = (int)((float)color.a * fade + 0.5f);
    if (alpha < 0) alpha = 0;
    if (alpha > 255) alpha = 255;
    rlColor4ub(color.r, color.g, color.b, (unsigned char)alpha);
    rlVertex3f(x, y, z);
}

// Shadow of a box: starts at the ground footprint and stretches away from the
// sun for "height" units. halfAlong is the footprint half size along the
// shadow direction, halfPerp is the half size across it. The base is dark and
// the far tip is lighter, so the shadow ends softly.
static void DrawGroundShadowRect(float cx, float cz, float height, const ShadowSun& sun, float halfAlong, float halfPerp)
{
    float reach = height * sun.length;
    float px = -sun.dirZ;
    float pz = sun.dirX;
    float along = halfAlong + reach * 0.5f;
    float midX = cx + sun.dirX * reach * 0.5f;
    float midZ = cz + sun.dirZ * reach * 0.5f;
    float xs[4];
    float zs[4];
    float fade[4];
    for (int i = 0; i < 4; i++)
    {
        float sa = (i == 0 || i == 3) ? 1.0f : -1.0f;
        float sp = (i < 2) ? 1.0f : -1.0f;
        xs[i] = midX + sun.dirX * along * sa + px * halfPerp * sp;
        zs[i] = midZ + sun.dirZ * along * sa + pz * halfPerp * sp;
        fade[i] = (sa > 0.0f) ? 0.22f : 1.0f; // far tip lighter than the base
    }
    // Wind the corners so the faces point up (back faces are culled).
    rlBegin(RL_TRIANGLES);
    ShadowVertex(xs[0], zs[0], sun.color, fade[0]); ShadowVertex(xs[2], zs[2], sun.color, fade[2]); ShadowVertex(xs[1], zs[1], sun.color, fade[1]);
    ShadowVertex(xs[0], zs[0], sun.color, fade[0]); ShadowVertex(xs[3], zs[3], sun.color, fade[3]); ShadowVertex(xs[2], zs[2], sun.color, fade[2]);
    rlEnd();
}

// Soft round shadow: darkest in the middle and transparent at the rim.
static void DrawGroundShadowBlob(float cx, float cz, float radius, const ShadowSun& sun)
{
    const int N = 16;
    float px = -sun.dirZ;
    float pz = sun.dirX;
    float xs[N];
    float zs[N];
    for (int i = 0; i < N; i++)
    {
        float a = 2.0f * PI * (float)i / (float)N;
        float ca = std::cos(a);
        float sa = std::sin(a);
        xs[i] = cx + sun.dirX * ca * radius + px * sa * radius;
        zs[i] = cz + sun.dirZ * ca * radius + pz * sa * radius;
    }
    // Wind the fan so the faces point up (back faces are culled).
    rlBegin(RL_TRIANGLES);
    for (int i = 0; i < N; i++)
    {
        int j = (i + 1) % N;
        ShadowVertex(cx, cz, sun.color, 1.0f);
        ShadowVertex(xs[j], zs[j], sun.color, 0.0f);
        ShadowVertex(xs[i], zs[i], sun.color, 0.0f);
    }
    rlEnd();
}

// Rounded shadow for the player, campfires and other small round things. It
// starts at the base and stretches away from the sun. The middle is dark and
// the rim fades to nothing, so it reads as a soft shadow.
static void DrawGroundShadowEllipse(float cx, float cz, float radius, float height, const ShadowSun& sun)
{
    const int N = 16;
    float reach = height * sun.length;
    float midX = cx + sun.dirX * reach * 0.5f;
    float midZ = cz + sun.dirZ * reach * 0.5f;
    float along = radius + reach * 0.5f;
    float px = -sun.dirZ;
    float pz = sun.dirX;
    float xs[N];
    float zs[N];
    for (int i = 0; i < N; i++)
    {
        float a = 2.0f * PI * (float)i / (float)N;
        float ca = std::cos(a);
        float sa = std::sin(a);
        xs[i] = midX + sun.dirX * ca * along + px * sa * radius;
        zs[i] = midZ + sun.dirZ * ca * along + pz * sa * radius;
    }
    // Wind the fan so the faces point up (back faces are culled).
    rlBegin(RL_TRIANGLES);
    for (int i = 0; i < N; i++)
    {
        int j = (i + 1) % N;
        ShadowVertex(midX, midZ, sun.color, 1.0f);
        ShadowVertex(xs[j], zs[j], sun.color, 0.0f);
        ShadowVertex(xs[i], zs[i], sun.color, 0.0f);
    }
    rlEnd();
}

// Tree shadow: a narrow band from the trunk base out to the crown, then a soft
// round shadow of the crown itself.
static void DrawGroundShadowTree(float cx, float cz, float crownHeight, float crownRadius, const ShadowSun& sun)
{
    float reach = crownHeight * sun.length;
    float fx = cx + sun.dirX * reach;
    float fz = cz + sun.dirZ * reach;
    float px = -sun.dirZ;
    float pz = sun.dirX;
    float trunkHalf = 0.20f;
    float ax = cx - px * trunkHalf, az = cz - pz * trunkHalf;
    float bx = cx + px * trunkHalf, bz = cz + pz * trunkHalf;
    float cax = fx - px * crownRadius * 0.75f, caz = fz - pz * crownRadius * 0.75f;
    float cbx = fx + px * crownRadius * 0.75f, cbz = fz + pz * crownRadius * 0.75f;
    // Same winding as the box shadow, so the faces point up.
    rlBegin(RL_TRIANGLES);
    ShadowVertex(ax, az, sun.color, 0.85f); ShadowVertex(bx, bz, sun.color, 0.85f); ShadowVertex(cbx, cbz, sun.color, 0.55f);
    ShadowVertex(ax, az, sun.color, 0.85f); ShadowVertex(cbx, cbz, sun.color, 0.55f); ShadowVertex(cax, caz, sun.color, 0.55f);
    rlEnd();
    DrawGroundShadowBlob(fx, fz, crownRadius, sun);
}

static void DrawWorldShadows(const Game& game, const Camera3D& camera, float aspect, Vector3 sunDir, float strength)
{
    ShadowSun sun;
    if (!SetupSunShadow(sunDir, strength, sun))
        return;

    // The shadow triangles must start a fresh batch: raylib drops triangles
    // that follow quads in the same batch.
    rlDrawRenderBatchActive();

    const Vector3 eye = game.player.position;
    auto Near = [&](const Vector3& p, float range) -> bool {
        float dx = p.x - eye.x;
        float dz = p.z - eye.z;
        return dx * dx + dz * dz <= range * range;
    };

    // Boulders, placed stone blocks and trees.
    for (const auto& box : game.boulders)
    {
        float radius = box.tree ? 5.0f : Vector3Length(box.halfSize) + 0.5f;
        if (!Near(box.center, 48.0f) || !InViewCone(camera, box.center, radius, aspect))
            continue;
        if (box.tree)
        {
            // Trees cast the shadow of their crown, high above the trunk.
            DrawGroundShadowTree(box.center.x, box.center.z, 4.0f, 1.5f, sun);
        }
        else
        {
            float along = std::fabs(sun.dirX) * box.halfSize.x + std::fabs(sun.dirZ) * box.halfSize.z;
            float perp = std::fabs(sun.dirZ) * box.halfSize.x + std::fabs(sun.dirX) * box.halfSize.z;
            DrawGroundShadowRect(box.center.x, box.center.z, box.halfSize.y * 2.0f, sun, along, perp);
        }
    }

    // Loose items on the ground.
    auto ItemShadows = [&](const std::vector<Item>& items) {
        for (const auto& item : items)
        {
            Vector3 half = GetItemHalfExtents(item.type);
            if (!Near(item.position, 48.0f) || !InViewCone(camera, item.position, Vector3Length(half) + 0.3f, aspect))
                continue;
            float along = std::fabs(sun.dirX) * half.x + std::fabs(sun.dirZ) * half.z;
            float perp = std::fabs(sun.dirZ) * half.x + std::fabs(sun.dirX) * half.z;
            DrawGroundShadowRect(item.position.x, item.position.z, half.y * 2.0f, sun, along, perp);
        }
    };
    ItemShadows(game.rocks);
    ItemShadows(game.sticks);
    ItemShadows(game.plants);
    ItemShadows(game.foods);

    for (const auto& fire : game.campfires)
    {
        if (!Near(fire.position, 48.0f) || !InViewCone(camera, fire.position, 2.5f, aspect))
            continue;
        DrawGroundShadowEllipse(fire.position.x, fire.position.z, 0.45f, 0.7f, sun);
    }

    // The player (seen when looking down) and other players.
    DrawGroundShadowEllipse(game.player.position.x, game.player.position.z, 0.34f, game.player.halfHeight * 2.0f, sun);
    for (const auto& remote : game.remotePlayers)
    {
        if (!Near(remote.position, 48.0f) || !InViewCone(camera, remote.position, 1.8f, aspect))
            continue;
        DrawGroundShadowEllipse(remote.position.x, remote.position.z, 0.34f, 1.8f, sun);
    }
    rlDrawRenderBatchActive();
}

static void DrawWorld(const Game& game, const Camera3D& camera, float aspect)
{
    // View culling: a thing behind the player or off screen is not drawn until
    // the player looks at it again. Each radius covers the whole model.
    for (const auto& box : game.boulders)
    {
        if (!InViewCone(camera, box.center, box.tree ? 5.0f : Vector3Length(box.halfSize) + 0.5f, aspect))
            continue;
        if (box.tree)
        {
            DrawTree(box);
            continue;
        }
        Color fill = box.placed ? Color{ 150, 150, 155, 255 } : Styles::BoulderColor;
        Color outline = box.placed ? Color{ 85, 85, 92, 255 } : Styles::BoulderOutline;
        DrawCube(box.center, box.halfSize.x * 2.0f, box.halfSize.y * 2.0f, box.halfSize.z * 2.0f, fill);
        DrawCubeWires(box.center, box.halfSize.x * 2.0f, box.halfSize.y * 2.0f, box.halfSize.z * 2.0f, outline);
    }

    // Other players in a shared world.
    for (const auto& remote : game.remotePlayers)
    {
        unsigned int h = 2166136261u;
        for (unsigned char c : remote.uid) h = (h ^ c) * 16777619u;
        Color body = Color{ (unsigned char)(80 + (h & 127)), (unsigned char)(90 + ((h >> 8) & 127)), (unsigned char)(110 + ((h >> 16) & 127)), 255 };
        Vector3 p = remote.position;
        if (!InViewCone(camera, { p.x, p.y + 0.3f, p.z }, 1.8f, aspect))
            continue;
        DrawCube({ p.x, p.y, p.z }, 0.5f, 0.9f, 0.4f, body);
        DrawCubeWires({ p.x, p.y, p.z }, 0.5f, 0.9f, 0.4f, RAYWHITE);
        DrawCube({ p.x, p.y + 0.68f, p.z }, 0.46f, 0.46f, 0.46f, Color{ 238, 205, 175, 255 });
        DrawCube({ p.x, p.y - 0.66f, p.z }, 0.42f, 0.55f, 0.36f, Color{ 50, 60, 92, 255 });
    }

    for (const auto& fire : game.campfires)
    {
        if (!InViewCone(camera, fire.position, 2.5f, aspect))
            continue;
        DrawCampfire(fire);
    }

    for (const auto& rock : game.rocks)
    {
        if (!InViewCone(camera, rock.position, 1.6f, aspect))
            continue;
        DrawRockItem(rock);
    }

    for (const auto& stick : game.sticks)
    {
        if (!InViewCone(camera, stick.position, 2.4f, aspect))
            continue;
        DrawStickItem(stick);
    }

    for (const auto& plant : game.plants)
    {
        if (!InViewCone(camera, plant.position, 2.2f, aspect))
            continue;
        DrawPlantItem(plant);
    }

    for (const auto& food : game.foods)
    {
        if (!InViewCone(camera, food.position, 1.2f, aspect))
            continue;
        DrawFoodItem(food);
    }

    DrawPlayerModel(game.player);
}

void DrawGameScene(const Game& game, int screenWidth, int screenHeight)
{
    Camera3D camera = { 0 };
    UpdateCamera(game.player.yaw, game.player.pitch, game.player.position, camera, PlayerEyeHeight(game.player));

    float aspect = (float)screenWidth / (float)screenHeight;
    BeginMode3D(camera);

    // The sun lights the land and casts the shadows of everything on it.
    Vector3 sunDir = Sky::SunDirection(game.worldTime);
    float sunStrength = Sky::SunStrength(game.worldTime);
    Terrain::UpdateSunLight(sunDir, sunStrength, Sky::SunColor(game.worldTime));

    DrawWorld(game, camera, aspect);

    DrawTerrainMesh();

    DrawWorldShadows(game, camera, aspect, sunDir, sunStrength);

    if (game.inventory.showDropPreview)
    {
        // Build mode: draw a ghost at the exact place the item will go. Green
        // means the game will accept the move, red means it will refuse it.
        ItemType previewType = GetSelectedPlaceableType(game);
        PlacementPreview plan = ComputePlacement(game, previewType);
        if (plan.hasItem && previewType != ItemType::Empty)
        {
            Vector3 pos = plan.position;
            Color ghost = plan.valid ? Color{ 90, 230, 130, 135 } : Color{ 240, 90, 90, 135 };
            Color wire = plan.valid ? Color{ 170, 255, 195, 255 } : Color{ 255, 150, 150, 255 };
            Vector3 half = GetItemHalfExtents(previewType);
            float w = half.x * 2.0f, h = half.y * 2.0f, d = half.z * 2.0f;
            if (previewType == ItemType::Campfire) ghost = plan.valid ? Color{ 255, 165, 70, 150 } : ghost;
            DrawCube(pos, w, h, d, ghost);
            DrawCubeWires(pos, w, h, d, wire);

            // Ground marker: a ring on the terrain under the target and a thin
            // line up to the ghost, so height and slope are easy to read.
            float groundY = Terrain::Height(pos.x, pos.z);
            if (groundY < Terrain::WaterLevel) groundY = Terrain::WaterLevel;
            DrawCircle3D({ pos.x, groundY + 0.04f, pos.z }, 0.45f, { 1.0f, 0.0f, 0.0f }, 90.0f, wire);
            DrawLine3D({ pos.x, groundY, pos.z }, { pos.x, pos.y, pos.z }, wire);
        }
    }

    EndMode3D();

    // Night tint and stars in 2D (before the HUD, so the HUD stays bright).
    Sky::DrawOverlay(game.player, game.worldTime, screenWidth, screenHeight);

    // Sun and the two moons: 3D spheres far from the camera, drawn after the
    // night tint so they stay bright.
    BeginMode3D(camera);
    Sky::DrawBodies(camera, game.worldTime, screenWidth, screenHeight);
    EndMode3D();

    if (game.inventory.showDropPreview)
    {
        ItemType previewType = GetSelectedPlaceableType(game);
        PlacementPreview plan = ComputePlacement(game, previewType);
        std::string label;
        Color color = Color{ 225, 232, 248, 255 };
        if (previewType == ItemType::Empty)
        {
            label = "Build mode ON - select an item (1-3)";
        }
        else if (plan.valid)
        {
            label = std::string(GetItemTypeName(previewType)) + (previewType == ItemType::Campfire || previewType == ItemType::Block ? " - ready to place" : " - ready to drop");
            color = Color{ 160, 240, 180, 255 };
        }
        else
        {
            label = std::string(GetItemTypeName(previewType)) + " - " + (plan.reason ? plan.reason : "Cannot place here");
            color = Color{ 255, 160, 160, 255 };
        }
        int tw = MeasureText(label.c_str(), 22);
        int lx = screenWidth / 2 - tw / 2;
        int ly = screenHeight / 2 + 28;
        DrawText(label.c_str(), lx + 1, ly + 1, 22, Color{ 0, 0, 0, 200 });
        DrawText(label.c_str(), lx, ly, 22, color);
    }

    ItemHit hit = RaycastItem(game);
    if (hit.hit)
    {
        // Show the name of the thing under the crosshair.
        std::string itemName;
        if (hit.type == ItemTypeKind::Boulder)
        {
            if (hit.index >= 0 && hit.index < (int)game.boulders.size() && game.boulders[hit.index].tree)
            {
                const BoxCollider& box = game.boulders[hit.index];
                itemName = TreeKindName(box.treeKind);
                if (box.treeKind == (int)TreeKind::Apple)
                    itemName += " (" + std::to_string(box.fruit) + (box.fruit == 1 ? " apple)" : " apples)");
            }
            else
            {
                itemName = "Boulder";
            }
        }
        else
        {
            itemName = GetItemTypeName(hit.item);
            if (hit.type == ItemTypeKind::Plant && hit.item == ItemType::Bush &&
                hit.index >= 0 && hit.index < (int)game.plants.size() && game.plants[hit.index].variant != 0)
                itemName += " (empty)";
        }

        int textWidth = MeasureText(itemName.c_str(), 20);
        int nameX = screenWidth / 2 - textWidth / 2;
        int nameY = screenHeight / 2 - 60;
        // Dark shadow under white text so the name stays readable on any background.
        DrawText(itemName.c_str(), nameX + 1, nameY + 1, 20, BLACK);
        DrawText(itemName.c_str(), nameX, nameY, 20, RAYWHITE);
    }
    else
    {
        // Lake water under the crosshair: tell the player they can drink.
        AimHit aim = RaycastAim(game, 4.5f);
        if ((aim.hit && aim.water) || PlayerInLakeWater(game))
        {
            const char* hint = "Lake water - press E to drink";
            int textWidth = MeasureText(hint, 20);
            int nameX = screenWidth / 2 - textWidth / 2;
            int nameY = screenHeight / 2 - 60;
            DrawText(hint, nameX + 1, nameY + 1, 20, BLACK);
            DrawText(hint, nameX, nameY, 20, Color{ 170, 220, 255, 255 });
        }
    }

    DrawInventoryUI(game.inventory, screenWidth, screenHeight);
    DrawSelectedItemPanel(game.inventory, screenWidth, screenHeight);
    DrawHeldItemText(game.inventory, screenWidth, screenHeight);
    DrawStaminaBar(game.player, screenWidth, screenHeight);

    // Clock at the top right: day number and time of day.
    {
        char clockText[48];
        Sky::FormatClock(game.worldTime, clockText, (int)sizeof(clockText));
        int clockW = MeasureText(clockText, 24);
        int clockX = screenWidth - clockW - 28;
        DrawRectangle(clockX - 14, 18, clockW + 28, 40, Color{ 16, 22, 40, 170 });
        DrawText(clockText, clockX + 1, 27, 24, Color{ 0, 0, 0, 180 });
        DrawText(clockText, clockX, 26, 24, Color{ 228, 236, 250, 255 });
    }

    if (game.messageTimer > 0.0f && !game.message.empty())
    {
        int textWidth = MeasureText(game.message.c_str(), 26);
        int boxX = screenWidth / 2 - textWidth / 2 - 18;
        int boxY = 96;
        DrawRectangle(boxX, boxY, textWidth + 36, 44, Color{ 20, 26, 44, 210 });
        DrawRectangleLines(boxX, boxY, textWidth + 36, 44, Color{ 120, 150, 210, 255 });
        DrawText(game.message.c_str(), screenWidth / 2 - textWidth / 2, boxY + 9, 26, RAYWHITE);
    }

    DrawCrosshair(screenWidth, screenHeight, WHITE);
}

// World system implementation
namespace fs = std::filesystem;

static std::string GetWorldsPath()
{
    return (fs::path(GetApplicationDirectory()) / "worlds").string();
}

// Older builds stored worlds relative to the process working directory. Import
// those saves the first time the world list is opened, so the new fixed path
// does not hide existing player data.
static void ImportLegacyWorlds()
{
    const fs::path saveDirectory = GetWorldsPath();
    const fs::path legacyDirectory = fs::current_path() / "worlds";
    if (legacyDirectory == saveDirectory || !fs::exists(legacyDirectory))
        return;

    std::error_code error;
    fs::create_directories(saveDirectory, error);
    if (error)
        return;

    for (const auto& entry : fs::directory_iterator(legacyDirectory, error))
    {
        if (error)
            return;
        if (!entry.is_regular_file() || entry.path().extension() != ".wld")
            continue;

        const fs::path destination = saveDirectory / entry.path().filename();
        fs::copy_file(entry.path(), destination, fs::copy_options::skip_existing, error);
        error.clear();
    }
}

static std::string GetWorldFilePath(const std::string& worldName)
{
    return GetWorldsPath() + "/" + worldName + ".wld";
}

bool WorldExists(const std::string& worldName)
{
    if (!IsValidWorldName(worldName))
        return false;
    std::string path = GetWorldFilePath(worldName);
    return fs::exists(path);
}

bool IsValidWorldName(const std::string& worldName)
{
    if (worldName.empty() || worldName.size() > 16 || worldName == "." || worldName == "..")
        return false;

    return worldName.find_first_of("\\/:*?\"<>|") == std::string::npos;
}

std::vector<WorldData> GetWorldList()
{
    std::vector<WorldData> worlds;
    ImportLegacyWorlds();
    std::string worldsPath = GetWorldsPath();

    if (!fs::exists(worldsPath))
    {
        fs::create_directory(worldsPath);
        return worlds;
    }

    for (const auto& entry : fs::directory_iterator(worldsPath))
    {
        if (entry.path().extension() == ".wld")
        {
            std::string filename = entry.path().stem().string();
            WorldData world;
            world.name = filename;

            // Read friends allowed from world file
            std::string filepath = GetWorldFilePath(filename);
            std::ifstream file(filepath);
            if (file.is_open())
            {
                std::string line;
                while (std::getline(file, line))
                {
                    std::istringstream iss(line);
                    std::string type;
                    iss >> type;
                    if (type == "friends")
                    {
                        int friendsValue;
                        iss >> friendsValue;
                        world.friendsAllowed = (friendsValue != 0);
                        break;
                    }
                }
                file.close();
            }

            worlds.push_back(world);
        }
    }

    std::sort(worlds.begin(), worlds.end(), [](const WorldData& a, const WorldData& b)
    {
        return a.name < b.name;
    });

    return worlds;
}

static std::string BuildWorldText(const Game& game)
{
    std::ostringstream file;

    // Write player position
    file << "player " << game.player.position.x << " " << game.player.position.y << " " << game.player.position.z << "\n";

    // Write friends allowed
    file << "friends " << (game.friendsAllowed ? 1 : 0) << "\n";

    // Survival stats
    file << "survival " << game.player.hunger << " " << game.player.thirst << " " << game.player.health << "\n";

    // World clock (seconds since the world started)
    file << "time " << game.worldTime << "\n";

    // Write inventory
    file << "inventory\n";
    for (int i = 0; i < Inventory::SLOT_COUNT; i++)
    {
        const ItemStack& slot = game.inventory.slots[i];
        file << "  slot " << i << " " << (int)slot.type << " " << slot.count << "\n";
    }
    file << "selectedHotbar " << game.inventory.selectedHotbar << "\n";

    // Write rocks (type is the ItemType number; old saves have no type)
    file << "rocks " << game.rocks.size() << "\n";
    for (const auto& rock : game.rocks)
    {
        file << "  rock " << rock.position.x << " " << rock.position.y << " " << rock.position.z << " " << (int)rock.type << "\n";
    }

    // Write sticks
    file << "sticks " << game.sticks.size() << "\n";
    for (const auto& stick : game.sticks)
    {
        file << "  stick " << stick.position.x << " " << stick.position.y << " " << stick.position.z << " " << (int)stick.type << "\n";
    }

    // Write plants (type and variant: 0 = normal, 1 = berry bush already picked)
    file << "plants " << game.plants.size() << "\n";
    for (const auto& plant : game.plants)
    {
        file << "  plant " << plant.position.x << " " << plant.position.y << " " << plant.position.z << " " << (int)plant.type << " " << plant.variant << "\n";
    }

    // Fruit lying on the ground
    file << "foods " << game.foods.size() << "\n";
    for (const auto& food : game.foods)
    {
        file << "  food " << food.position.x << " " << food.position.y << " " << food.position.z << " " << (int)food.type << "\n";
    }

    // Write explored map cells (one row of MAP_CELLS bits per line)
    file << "explored " << MAP_CELLS * MAP_CELLS << "\n";
    for (int i = 0; i < MAP_CELLS * MAP_CELLS; i++)
    {
        bool seen = i < (int)game.explored.size() && game.explored[i] != 0;
        file << (seen ? '1' : '0');
        if ((i + 1) % MAP_CELLS == 0)
            file << "\n";
    }

    // Placed campfires
    file << "campfires " << game.campfires.size() << "\n";
    for (const auto& fire : game.campfires)
    {
        file << "  campfire " << fire.position.x << " " << fire.position.y << " " << fire.position.z << "\n";
    }

    // Stone blocks placed by the player (world boulders are rebuilt on load)
    int placedBlocks = 0;
    for (const auto& box : game.boulders)
    {
        if (box.placed) placedBlocks++;
    }
    file << "blocks " << placedBlocks << "\n";
    for (const auto& box : game.boulders)
    {
        if (box.placed)
            file << "  block " << box.center.x << " " << box.center.y << " " << box.center.z << "\n";
    }

    // Trees chopped by the player
    file << "removedTrees " << game.removedTrees.size() << "\n";
    for (const auto& pos : game.removedTrees)
        file << "  tree " << pos.x << " " << pos.y << " " << pos.z << "\n";

    // Multiplayer access rules
    file << "mpWhitelistOnly " << (game.mpWhitelistOnly ? 1 : 0) << "\n";
    file << "mpWhitelist " << game.mpWhitelist.size() << "\n";
    for (const auto& id : game.mpWhitelist)
        file << "  wl " << id << "\n";
    file << "mpBanned " << game.mpBanned.size() << "\n";
    for (const auto& id : game.mpBanned)
        file << "  ban " << id << "\n";

    return file.str();
}

std::string SaveWorldToText(const Game& game)
{
    return BuildWorldText(game);
}

bool SaveWorld(const Game& game, const std::string& worldName)
{
    if (!IsValidWorldName(worldName))
        return false;
    ImportLegacyWorlds();
    std::string worldsPath = GetWorldsPath();
    if (!fs::exists(worldsPath))
        fs::create_directory(worldsPath);
    std::ofstream out(GetWorldFilePath(worldName));
    if (!out.is_open())
        return false;
    out << BuildWorldText(game);
    out.close();
    return !out.fail();
}

bool LoadWorld(Game& game, const std::string& worldName)
{
    if (!IsValidWorldName(worldName))
        return false;
    std::ifstream in(GetWorldFilePath(worldName), std::ios::binary);
    if (!in.is_open())
        return false;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    return LoadWorldFromText(game, buffer.str(), worldName);
}

bool LoadWorldFromText(Game& game, const std::string& text, const std::string& worldName)
{
    std::istringstream file(text);
    ResetWorld(game);

    // Clear default items to prevent duplication.
    // Boulders are static authored world geometry (from ResetWorld) and are kept.
    game.rocks.clear();
    game.sticks.clear();
    game.plants.clear();
    game.foods.clear();

    std::string line;
    while (std::getline(file, line))
    {
        if (line.empty() || line[0] == '#')
            continue;

        std::istringstream iss(line);
        std::string type;
        iss >> type;

        if (type == "player")
        {
            iss >> game.player.position.x >> game.player.position.y >> game.player.position.z;
        }
        else if (type == "friends")
        {
            int friendsValue;
            iss >> friendsValue;
            game.friendsAllowed = (friendsValue != 0);
        }
        else if (type == "survival")
        {
            float hunger = 100.0f, thirst = 100.0f, health = 100.0f;
            if (iss >> hunger >> thirst >> health)
            {
                if (std::isfinite(hunger)) game.player.hunger = std::clamp(hunger, 0.0f, game.player.maxHunger);
                if (std::isfinite(thirst)) game.player.thirst = std::clamp(thirst, 0.0f, game.player.maxThirst);
                if (std::isfinite(health)) game.player.health = std::clamp(health, 0.01f, game.player.maxHealth);
            }
        }
        else if (type == "time")
        {
            double savedTime = 0.0;
            if (iss >> savedTime && std::isfinite(savedTime) && savedTime >= 0.0)
                game.worldTime = savedTime;
        }
        else if (type == "inventory")
        {
            // Inventory items follow
        }
        else if (type == "slot")
        {
            int index, typeInt, count;
            iss >> index >> typeInt >> count;
            if (index >= 0 && index < Inventory::SLOT_COUNT && typeInt >= (int)ItemType::Empty && typeInt < (int)ItemType::Count && count >= 0)
            {
                game.inventory.slots[index].type = (ItemType)typeInt;
                game.inventory.slots[index].count = typeInt == (int)ItemType::Empty ? 0 : count;
            }
        }
        else if (type == "selectedHotbar")
        {
            iss >> game.inventory.selectedHotbar;
            if (game.inventory.selectedHotbar < 0 || game.inventory.selectedHotbar >= Inventory::HOTBAR_COUNT)
                game.inventory.selectedHotbar = 0;
        }
        else if (type == "rocks")
        {
            int count = 0;
            if (!(iss >> count) || count < 0) count = 0;
            if (count > MAX_SAVED_ITEMS) count = MAX_SAVED_ITEMS;
            for (int i = 0; i < count; i++)
            {
                if (!std::getline(file, line)) break;
                std::istringstream rockIss(line);
                std::string rockType;
                float x, y, z;
                if (!(rockIss >> rockType >> x >> y >> z)) continue;
                if (rockType != "rock") continue;
                if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) continue;
                int typeInt = (int)ItemType::Rock;
                if (rockIss >> typeInt)
                {
                    if (typeInt <= 0 || typeInt >= (int)ItemType::Count || GetItemFamily((ItemType)typeInt) != ItemFamily::Rock)
                        typeInt = (int)ItemType::Rock;
                }
                Item rock;
                rock.type = (ItemType)typeInt;
                rock.position = { x, y, z };
                rock.velocity = { 0, 0, 0 };
                rock.mass = GetItemMass(rock.type);
                rock.onGround = true;
                game.rocks.push_back(rock);
            }
        }
        else if (type == "sticks")
        {
            int count = 0;
            if (!(iss >> count) || count < 0) count = 0;
            if (count > MAX_SAVED_ITEMS) count = MAX_SAVED_ITEMS;
            for (int i = 0; i < count; i++)
            {
                if (!std::getline(file, line)) break;
                std::istringstream stickIss(line);
                std::string stickType;
                float x, y, z;
                if (!(stickIss >> stickType >> x >> y >> z)) continue;
                if (stickType != "stick") continue;
                if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) continue;
                int typeInt = (int)ItemType::Stick;
                if (stickIss >> typeInt)
                {
                    if (typeInt <= 0 || typeInt >= (int)ItemType::Count || GetItemFamily((ItemType)typeInt) != ItemFamily::Stick)
                        typeInt = (int)ItemType::Stick;
                }
                Item stick;
                stick.type = (ItemType)typeInt;
                stick.position = { x, y, z };
                stick.velocity = { 0, 0, 0 };
                stick.mass = GetItemMass(stick.type);
                stick.onGround = true;
                game.sticks.push_back(stick);
            }
        }
        else if (type == "plants")
        {
            int count = 0;
            if (!(iss >> count) || count < 0) count = 0;
            if (count > MAX_SAVED_ITEMS) count = MAX_SAVED_ITEMS;
            for (int i = 0; i < count; i++)
            {
                if (!std::getline(file, line)) break;
                std::istringstream plantIss(line);
                std::string plantType;
                float x, y, z;
                if (!(plantIss >> plantType >> x >> y >> z)) continue;
                if (plantType != "plant") continue;
                if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) continue;
                int typeInt = (int)ItemType::Plant;
                int variant = 0;
                if (plantIss >> typeInt)
                {
                    if (typeInt <= 0 || typeInt >= (int)ItemType::Count || GetItemFamily((ItemType)typeInt) != ItemFamily::Plant)
                        typeInt = (int)ItemType::Plant;
                    plantIss >> variant;
                }
                Item plant;
                plant.type = (ItemType)typeInt;
                plant.position = { x, y, z };
                plant.velocity = { 0, 0, 0 };
                plant.mass = GetItemMass(plant.type);
                plant.onGround = true;
                plant.variant = variant;
                game.plants.push_back(plant);
            }
        }
        else if (type == "foods")
        {
            int count = 0;
            if (!(iss >> count) || count < 0) count = 0;
            if (count > MAX_SAVED_ITEMS) count = MAX_SAVED_ITEMS;
            for (int i = 0; i < count; i++)
            {
                if (!std::getline(file, line)) break;
                std::istringstream foodIss(line);
                std::string foodType;
                float x, y, z;
                if (!(foodIss >> foodType >> x >> y >> z)) continue;
                if (foodType != "food") continue;
                if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) continue;
                int typeInt = (int)ItemType::Apple;
                if (foodIss >> typeInt)
                {
                    if (typeInt <= 0 || typeInt >= (int)ItemType::Count || GetItemFamily((ItemType)typeInt) != ItemFamily::Food)
                        typeInt = (int)ItemType::Apple;
                }
                Item food;
                food.type = (ItemType)typeInt;
                food.position = { x, y, z };
                food.velocity = { 0, 0, 0 };
                food.mass = GetItemMass(food.type);
                food.onGround = true;
                game.foods.push_back(food);
            }
        }
        else if (type == "campfires")
        {
            int count = 0;
            if (!(iss >> count) || count < 0) count = 0;
            if (count > MAX_SAVED_ITEMS) count = MAX_SAVED_ITEMS;
            game.campfires.clear();
            for (int i = 0; i < count; i++)
            {
                if (!std::getline(file, line)) break;
                std::istringstream fireIss(line);
                std::string fireType;
                float x, y, z;
                if (!(fireIss >> fireType >> x >> y >> z)) continue;
                if (fireType != "campfire") continue;
                if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) continue;
                Item fire;
                fire.type = ItemType::Campfire;
                fire.position = { x, y, z };
                fire.velocity = { 0, 0, 0 };
                fire.mass = 1.0f;
                fire.onGround = true;
                game.campfires.push_back(fire);
            }
        }
        else if (type == "blocks")
        {
            int count = 0;
            if (!(iss >> count) || count < 0) count = 0;
            if (count > MAX_SAVED_ITEMS) count = MAX_SAVED_ITEMS;
            for (int i = 0; i < count; i++)
            {
                if (!std::getline(file, line)) break;
                std::istringstream blockIss(line);
                std::string blockType;
                float x, y, z;
                if (!(blockIss >> blockType >> x >> y >> z)) continue;
                if (blockType != "block") continue;
                if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) continue;
                BoxCollider block;
                block.center = { x, y, z };
                block.halfSize = { 0.5f, 0.5f, 0.5f };
                block.placed = true;
                game.boulders.push_back(block);
            }
        }
        else if (type == "removedTrees")
        {
            int count = 0;
            if (!(iss >> count) || count < 0) count = 0;
            if (count > 1000) count = 1000;
            for (int i = 0; i < count; i++)
            {
                if (!std::getline(file, line)) break;
                std::istringstream treeIss(line);
                std::string treeType;
                float x, y, z;
                if (!(treeIss >> treeType >> x >> y >> z)) continue;
                if (treeType != "tree") continue;
                if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) continue;
                game.removedTrees.push_back({ x, y, z });
            }
        }
        else if (type == "mpWhitelistOnly")
        {
            int value = 0;
            iss >> value;
            game.mpWhitelistOnly = (value != 0);
        }
        else if (type == "mpWhitelist" || type == "mpBanned")
        {
            bool whitelist = (type == "mpWhitelist");
            int count = 0;
            if (!(iss >> count) || count < 0) count = 0;
            if (count > 500) count = 500;
            std::vector<std::string>& target = whitelist ? game.mpWhitelist : game.mpBanned;
            target.clear();
            for (int i = 0; i < count; i++)
            {
                if (!std::getline(file, line)) break;
                std::istringstream idIss(line);
                std::string tag, id;
                if (!(idIss >> tag >> id)) continue;
                if (tag != (whitelist ? "wl" : "ban") || id.empty()) continue;
                target.push_back(id);
            }
        }
        else if (type == "explored")
        {
            int total = 0;
            if (iss >> total && total == MAP_CELLS * MAP_CELLS)
            {
                for (int i = 0; i < total; i++)
                {
                    char c = 0;
                    if (!(file >> c)) break;
                    if (c != '0' && c != '1') break;
                    game.explored[i] = (c == '1') ? 1 : 0;
                }
            }
        }
    }

    // Remove tree trunks that were chopped in this world.
    for (const Vector3& removed : game.removedTrees)
    {
        for (size_t i = 0; i < game.boulders.size(); i++)
        {
            const BoxCollider& box = game.boulders[i];
            if (box.tree && std::fabs(box.center.x - removed.x) < 0.05f && std::fabs(box.center.z - removed.z) < 0.05f)
            {
                game.boulders.erase(game.boulders.begin() + i);
                break;
            }
        }
    }

    // Older saves can have several items in one slot. Items do not stack any
    // more, so move the extras into empty slots and keep one item per slot.
    for (int i = 0; i < Inventory::SLOT_COUNT; i++)
    {
        ItemStack& slot = game.inventory.slots[i];
        if (slot.type == ItemType::Empty || slot.count <= 0)
        {
            slot.type = ItemType::Empty;
            slot.count = 0;
            continue;
        }
        int extra = slot.count - 1;
        slot.count = 1;
        for (int j = 0; j < Inventory::SLOT_COUNT && extra > 0; j++)
        {
            ItemStack& target = game.inventory.slots[j];
            if (target.type == ItemType::Empty || target.count <= 0)
            {
                target.type = slot.type;
                target.count = 1;
                extra--;
            }
        }
    }

    game.currentWorldName = worldName;
    return true;
}

void GenerateWorld(Game& game)
{
    ResetWorld(game);
}

bool DeleteWorld(const std::string& worldName)
{
    if (!IsValidWorldName(worldName))
        return false;
    std::string filepath = GetWorldFilePath(worldName);
    return fs::remove(filepath);
}

bool RenameWorld(const std::string& oldName, const std::string& newName)
{
    if (!IsValidWorldName(oldName) || !IsValidWorldName(newName) || WorldExists(newName))
        return false;
    std::string oldPath = GetWorldFilePath(oldName);
    std::string newPath = GetWorldFilePath(newName);
    try
    {
        fs::rename(oldPath, newPath);
        return true;
    }
    catch (...)
    {
        return false;
    }
}
