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
#include "sunlight.h"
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
        case ItemType::Bandage:  return { 0.18f, 0.08f, 0.14f };
        case ItemType::Medkit:   return { 0.26f, 0.12f, 0.20f };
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
        { ItemType::Rock, 3.0f, 29.0f }, { ItemType::Flint, -3.0f, 29.3f },
        { ItemType::MossRock, 5.0f, 29.5f }, { ItemType::Rock, -5.0f, 29.5f },
        { ItemType::Twig, 2.0f, 28.5f }, { ItemType::Stick, -2.0f, 28.7f },
        { ItemType::Branch, 6.0f, 31.0f }, { ItemType::Twig, -6.0f, 31.0f },
        { ItemType::Flower, 1.0f, 28.1f }, { ItemType::Flower, -3.0f, 28.0f },
        { ItemType::Fern, 3.5f, 27.9f }, { ItemType::Herb, -1.5f, 27.9f },
        { ItemType::Plant, 6.5f, 33.0f }, { ItemType::Bush, -6.5f, 33.0f },
        { ItemType::Bush, 4.5f, 29.5f }, { ItemType::Herb, 0.5f, 28.1f }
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
            Vector3 spawn = ShipSpawnPoint();
            if (std::fabs(p.x - spawn.x) < 6.0f && std::fabs(p.y - spawn.z) < 6.0f)
                continue; // keep the spawn point clear
            if (Terrain::InCrashCrater(p.x, p.y, 4.0f))
                continue; // keep the crash site and crater rim clear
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
            Vector3 spawn = ShipSpawnPoint();
            if (std::fabs(p.x - spawn.x) < 2.5f && std::fabs(p.y - spawn.z) < 2.5f)
                continue; // keep the spawn point clear
            if (Terrain::InCrashCrater(p.x, p.y, 1.6f))
                continue; // keep the crater floor clear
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
    // Player spawns on the deck of the ship base, in the middle of the map.
    Vector3 spawn = ShipSpawnPoint();
    float startY = GetTerrainHeight(spawn.x, spawn.z) + PLAYER_HALF_SIZE.y;
    player.position = { spawn.x, startY, spawn.z };
    player.velocity = { 0.0f, 0.0f, 0.0f };
    player.yaw = 0.0f; // look forward at the crashed ship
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
    player.dead = false;
    player.bleeding = false;
    player.bleedTimer = 0.0f;
    player.bleedTick = 0.0f;
    player.heartPhase = 0.0f;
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
    game.holdKind = 0;
    game.holdProgress = 0.0f;
    game.holdLabel.clear();
    game.holdTargetUid.clear();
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

    // Solid hitboxes for the crashed ship and the large crater-rim rocks.
    // They are fixed world parts: they block movement, item drops and building,
    // but they cannot be picked up or broken with the pickaxe.
    {
        auto AddFixed = [&](float x, float z, float halfX, float halfY, float halfZ, float lift) {
            BoxCollider part;
            part.center = { x, GetTerrainHeight(x, z) + lift, z };
            part.halfSize = { halfX, halfY, halfZ };
            part.fixed = true;
            game.boulders.push_back(part);
        };
        const float cz = Terrain::CrashZ;
        // The ship is turned 32 degrees, so the hitboxes follow the hull,
        // nose, attached wing and broken wing in world space.
        AddFixed(-1.5f, cz - 3.1f, 1.9f, 1.3f, 1.6f, 1.3f);
        AddFixed(-0.1f, cz - 4.1f, 2.1f, 1.3f, 1.25f, 1.3f);
        AddFixed(-0.1f, cz - 0.3f, 1.55f, 1.45f, 2.1f, 1.45f);
        AddFixed(1.6f, cz + 3.2f, 1.05f, 1.0f, 1.8f, 1.0f);
        AddFixed(2.8f, cz - 1.8f, 2.1f, 0.45f, 1.15f, 0.45f);
        AddFixed(-3.2f, cz + 2.1f, 1.8f, 0.5f, 1.1f, 0.5f);
        // Large rim rocks.
        AddFixed(-6.2f, cz - 2.6f, 0.75f, 0.62f, 0.7f, 0.55f);
        AddFixed(6.4f, cz + 1.6f, 0.68f, 0.55f, 0.72f, 0.48f);
        AddFixed(3.8f, cz + 5.4f, 0.7f, 0.58f, 0.68f, 0.5f);
        AddFixed(-3.3f, cz + 5.1f, 0.78f, 0.64f, 0.76f, 0.56f);
    }

    PopulateWorld(game);

    // Never spawn the player inside an item: clear loose items at the spawn.
    Vector3 spawnPoint = ShipSpawnPoint();
    auto ClearAtSpawn = [&](std::vector<Item>& items) {
        items.erase(std::remove_if(items.begin(), items.end(), [spawnPoint](const Item& item) {
            return std::fabs(item.position.x - spawnPoint.x) < 1.4f && std::fabs(item.position.z - spawnPoint.z) < 1.4f;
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
        if (box.fixed)
            continue; // ship parts and rim rocks cannot be targeted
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

// Player died: the screen goes black at once and the death screen opens. The
// dead state is saved, so a player who rejoins the world is still dead.
static void KillPlayer(Game& game)
{
    Player& p = game.player;
    if (p.dead)
        return;
    p.dead = true;
    p.health = 0.0f;
    p.bleeding = false;
    p.bleedTimer = 0.0f;
    p.bleedTick = 0.0f;
    p.heartPhase = 0.0f;
    p.velocity = { 0.0f, 0.0f, 0.0f };
    p.jumpCharging = false;
    game.holdKind = 0;
    game.holdProgress = 0.0f;
    game.holdLabel.clear();
    game.holdTargetUid.clear();
    AudioPlay(GameSound::Hurt);
    game.state = GameState::Dead;
    if (!game.currentWorldName.empty() && (!game.mpConnected || game.hostingWorld))
        SaveWorld(game, game.currentWorldName);
}

void RespawnPlayer(Game& game)
{
    ResetPlayer(game.player);
    game.warnedHunger = false;
    game.warnedThirst = false;
    game.message.clear();
    game.messageTimer = 0.0f;
    game.state = GameState::Playing;
    if (!game.currentWorldName.empty() && (!game.mpConnected || game.hostingWorld))
        SaveWorld(game, game.currentWorldName);
}

// Survival: hunger and thirst slowly fall. Empty stats hurt the player;
// good stats and a nearby campfire heal. Bleeding hurts over time. When health
// reaches 0 the player dies. Below 50 health the heartbeat starts, slowly at
// first and stronger as health gets lower.
static void UpdateSurvival(Game& game, float dt)
{
    Player& p = game.player;
    if (p.dead)
        return;
    // Zero health means dead, checked before any healing takes place.
    if (p.health <= 0.0f)
    {
        KillPlayer(game);
        return;
    }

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

    // Bleeding: about 1.35 health lost each second. It stops by itself after
    // the timer runs out, or at once with a bandage.
    if (p.bleeding)
    {
        p.bleedTimer -= dt;
        p.bleedTick += dt;
        while (p.bleedTick >= 1.0f)
        {
            p.bleedTick -= 1.0f;
            p.health = std::max(0.0f, p.health - 1.35f);
        }
        if (p.bleedTimer <= 0.0f)
        {
            p.bleeding = false;
            p.bleedTimer = 0.0f;
            if (p.health > 0.0f)
                ShowGameMessage(game, "The bleeding stopped.");
        }
    }

    float lowSeverity = LowHealthSeverity(p);
    float damage = 0.0f;
    if (p.hunger <= 0.0f) damage += 1.2f;
    if (p.thirst <= 0.0f) damage += 1.6f;
    if (damage > 0.0f)
    {
        p.health = std::max(0.0f, p.health - damage * dt);
    }
    else if (!p.bleeding && p.hunger > 50.0f && p.thirst > 50.0f && p.health < p.maxHealth)
    {
        // Health comes back slower when health is low.
        float heal = (nearFire ? 2.0f : 0.8f) * (1.0f - 0.70f * lowSeverity);
        p.health = std::min(p.maxHealth, p.health + heal * dt);
    }

    if (p.health <= 0.0f)
    {
        KillPlayer(game);
        return;
    }

    // Heartbeat. The sound plays at the start of each beat, and the camera
    // pulse (drawn in DrawGameScene and main.cpp) reads the same phase.
    if (lowSeverity > 0.0f)
    {
        float bpm = HeartbeatBpm(lowSeverity);
        p.heartPhase += dt * bpm / 60.0f;
        if (p.heartPhase >= 1.0f)
        {
            p.heartPhase -= std::floor(p.heartPhase);
            AudioPlayHeartbeat(lowSeverity);
        }
    }
    else
    {
        p.heartPhase = 0.0f;
    }
}

// Nearest other player in reach for a revive or a bandage.
static RemotePlayer* NearestCoopTarget(Game& game, float maxDist)
{
    RemotePlayer* best = nullptr;
    float bestDist = maxDist * maxDist;
    for (auto& remote : game.remotePlayers)
    {
        float dx = remote.position.x - game.player.position.x;
        float dz = remote.position.z - game.player.position.z;
        float dy = remote.position.y - game.player.position.y;
        float d = dx * dx + dz * dz;
        if (d < bestDist && std::fabs(dy) < 3.5f)
        {
            bestDist = d;
            best = &remote;
        }
    }
    return best;
}

// 1 = a Medkit revive (5 s), 2 = a Bandage heal (1.5 s), 0 = nothing to do.
static int CoopActionFor(const Game& game, const RemotePlayer* target, float* needed)
{
    if (!target)
        return 0;
    if (target->dead)
    {
        // Only within 10 seconds of death, and only with a Medkit.
        if (target->deadAge < 10.0f && CountItem(game.inventory, ItemType::Medkit) > 0)
        {
            if (needed) *needed = 5.0f;
            return 1;
        }
        return 0;
    }
    if (target->bleeding && CountItem(game.inventory, ItemType::Bandage) > 0)
    {
        if (needed) *needed = 1.5f;
        return 2;
    }
    return 0;
}

// Hold E near another player to revive them or to bandage their bleeding.
static void UpdateCoopActions(Game& game, float dt)
{
    RemotePlayer* target = NearestCoopTarget(game, 3.5f);
    float needed = 1.0f;
    int kind = CoopActionFor(game, target, &needed);
    if (kind == 0 || !ActionDown(GameAction::Interact))
    {
        game.holdKind = 0;
        game.holdProgress = 0.0f;
        game.holdLabel.clear();
        game.holdTargetUid.clear();
        return;
    }

    game.holdLabel = (kind == 1 ? "Reviving " : "Bandaging ") + target->name + "...";
    if (game.holdKind != kind || game.holdTargetUid != target->uid)
    {
        game.holdKind = kind;
        game.holdTargetUid = target->uid;
        game.holdProgress = 0.0f;
    }
    game.holdNeeded = needed;
    game.holdProgress += dt;
    if (game.holdProgress < needed)
        return;

    if (kind == 1)
    {
        RemoveItem(game.inventory, ItemType::Medkit, 1);
        MultiplayerLocalEvent(game, "REVIVE|" + target->uid);
        ShowGameMessage(game, ("Medkit used on " + target->name + ".").c_str());
        AudioPlay(GameSound::Craft);
    }
    else
    {
        RemoveItem(game.inventory, ItemType::Bandage, 1);
        MultiplayerLocalEvent(game, "HEAL|" + target->uid + "|10|1");
        ShowGameMessage(game, ("Bandage used on " + target->name + ".").c_str());
        AudioPlay(GameSound::Craft);
    }
    game.holdKind = 0;
    game.holdProgress = 0.0f;
    game.holdLabel.clear();
    game.holdTargetUid.clear();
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
    if (slot.count <= 0)
        return;
    if (slot.type == ItemType::Bandage)
    {
        Player& p = game.player;
        p.health = std::min(p.maxHealth, p.health + 10.0f);
        bool stopped = p.bleeding;
        p.bleeding = false;
        p.bleedTimer = 0.0f;
        p.bleedTick = 0.0f;
        slot.count--;
        if (slot.count <= 0) { slot.type = ItemType::Empty; slot.count = 0; }
        ShowGameMessage(game, stopped ? "Bandage used: Health +10, bleeding stopped" : "Bandage used: Health +10");
        AudioPlay(GameSound::Eat);
        return;
    }
    if (slot.type == ItemType::Medkit)
    {
        ShowGameMessage(game, "Medkits revive dead friends. Hold E near them.");
        return;
    }
    if (!IsEdibleItem(slot.type))
    {
        ShowGameMessage(game, "Select an apple, berries, herb or bandage to use.");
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
    UpdateCoopActions(game, dt);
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
                if (target.fixed)
                {
                    ShowGameMessage(game, "That is part of the crash site.");
                    return;
                }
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

// ---- Crash site around the ship -----------------------------------------

static float CrashRand(int i, unsigned int seed)
{
    unsigned int h = (unsigned int)i * 374761393u + seed * 1442695041u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float)(h & 0xFFFFFFu) / (float)0xFFFFFFu;
}

static Color CrashColorMix(Color a, Color b, float t)
{
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    auto mixByte = [t](unsigned char x, unsigned char y) -> unsigned char {
        float v = (float)x + ((float)y - (float)x) * t;
        return (unsigned char)(v + 0.5f);
    };
    return Color{ mixByte(a.r, b.r), mixByte(a.g, b.g), mixByte(a.b, b.b), 255 };
}

// Brown, scorched ground layer over the crater and the crash skid mark. It
// follows the terrain height, so it never floats above the carved bowl.
static void DrawCrashGround(bool shadowPass)
{
    if (shadowPass)
        return;
    const float outer = Terrain::CrashRadius + 1.6f;
    const int segs = 56;
    const int rings = 16;
    const Color scorch = { 42, 31, 26, 255 };
    const Color dirt = { 90, 61, 38, 255 };
    const Color rim = { 124, 87, 52, 255 };
    const Color grass = { 70, 102, 50, 255 };

    auto GroundColor = [&](float r, float angle) -> Color {
        float n = 0.93f + 0.14f * CrashRand((int)(angle * 37.0f), 91u);
        Color c;
        if (r <= Terrain::CrashRadius)
        {
            float t = r / Terrain::CrashRadius;
            if (t < 0.42f)
                c = CrashColorMix(scorch, dirt, t / 0.42f);
            else
                c = CrashColorMix(dirt, rim, (t - 0.42f) / 0.58f);
        }
        else
        {
            float t = (r - Terrain::CrashRadius) / (outer - Terrain::CrashRadius);
            if (t > 1.0f) t = 1.0f;
            t = t * t * (3.0f - 2.0f * t);
            c = CrashColorMix(rim, grass, t);
        }
        c.r = (unsigned char)std::min(255.0f, (float)c.r * n);
        c.g = (unsigned char)std::min(255.0f, (float)c.g * n);
        c.b = (unsigned char)std::min(255.0f, (float)c.b * n);
        return c;
    };

    rlBegin(RL_TRIANGLES);
    for (int ring = 0; ring < rings; ring++)
    {
        float r0 = outer * (float)ring / (float)rings;
        float r1 = outer * (float)(ring + 1) / (float)rings;
        for (int s = 0; s < segs; s++)
        {
            float a0 = 2.0f * PI * (float)s / (float)segs;
            float a1 = 2.0f * PI * (float)(s + 1) / (float)segs;
            float x00 = Terrain::CrashX + std::cos(a0) * r0, z00 = Terrain::CrashZ + std::sin(a0) * r0;
            float x01 = Terrain::CrashX + std::cos(a1) * r0, z01 = Terrain::CrashZ + std::sin(a1) * r0;
            float x10 = Terrain::CrashX + std::cos(a0) * r1, z10 = Terrain::CrashZ + std::sin(a0) * r1;
            float x11 = Terrain::CrashX + std::cos(a1) * r1, z11 = Terrain::CrashZ + std::sin(a1) * r1;
            float y00 = Terrain::SurfaceHeight(x00, z00) + 0.045f;
            float y01 = Terrain::SurfaceHeight(x01, z01) + 0.045f;
            float y10 = Terrain::SurfaceHeight(x10, z10) + 0.045f;
            float y11 = Terrain::SurfaceHeight(x11, z11) + 0.045f;
            Color c0 = GroundColor(r0, (a0 + a1) * 0.5f);
            Color c1 = GroundColor(r1, (a0 + a1) * 0.5f);
            auto vertex = [](float x, float y, float z, Color c) {
                rlColor4ub(c.r, c.g, c.b, 255);
                rlVertex3f(x, y, z);
            };
            vertex(x00, y00, z00, c0); vertex(x01, y01, z01, c0); vertex(x10, y10, z10, c1);
            vertex(x01, y01, z01, c0); vertex(x11, y11, z11, c1); vertex(x10, y10, z10, c1);
        }
    }

    // Skid mark: a long dark scar where the ship ploughed in from the east.
    const float skidAngle = -0.58f;
    const float dirX = std::cos(skidAngle), dirZ = std::sin(skidAngle);
    const float perpX = -dirZ, perpZ = dirX;
    const int skidSteps = 14;
    for (int i = 0; i < skidSteps; i++)
    {
        float s0 = (float)i / (float)skidSteps;
        float s1 = (float)(i + 1) / (float)skidSteps;
        float d0 = Terrain::CrashRadius + 1.2f + s0 * 8.5f;
        float d1 = Terrain::CrashRadius + 1.2f + s1 * 8.5f;
        float w0 = 1.15f * (1.0f - 0.55f * s0);
        float w1 = 1.15f * (1.0f - 0.55f * s1);
        float cx0 = Terrain::CrashX + dirX * d0, cz0 = Terrain::CrashZ + dirZ * d0;
        float cx1 = Terrain::CrashX + dirX * d1, cz1 = Terrain::CrashZ + dirZ * d1;
        Color c0 = CrashColorMix(dirt, grass, s0);
        Color c1 = CrashColorMix(dirt, grass, s1);
        float xa0 = cx0 + perpX * w0, za0 = cz0 + perpZ * w0, xb0 = cx0 - perpX * w0, zb0 = cz0 - perpZ * w0;
        float xa1 = cx1 + perpX * w1, za1 = cz1 + perpZ * w1, xb1 = cx1 - perpX * w1, zb1 = cz1 - perpZ * w1;
        auto vertex = [](float x, float z, Color c) {
            rlColor4ub(c.r, c.g, c.b, 255);
            rlVertex3f(x, Terrain::SurfaceHeight(x, z) + 0.05f, z);
        };
        vertex(xa0, za0, c0); vertex(xb0, zb0, c0); vertex(xb1, zb1, c1);
        vertex(xa0, za0, c0); vertex(xb1, zb1, c1); vertex(xa1, za1, c1);
    }
    rlEnd();
}

// Rocks and dead, leafless plants around the crater rim.
static void DrawCrashDecor(bool shadowPass)
{
    const float cx = Terrain::CrashX;
    const float cz = Terrain::CrashZ;
    const Color rockA = { 108, 98, 88, 255 };
    const Color rockB = { 82, 74, 68, 255 };
    const Color rockLit = { 138, 124, 106, 255 };
    const Color deadA = { 92, 66, 42, 255 };
    const Color deadB = { 116, 88, 58, 255 };

    // Larger rim rocks sit on the crater lip. The four biggest ones have
    // fixed colliders in ResetWorld.
    const struct { float dx, dz, r; } rocks[] = {
        { -6.2f, -2.6f, 0.78f }, { 6.4f, 1.6f, 0.70f },
        { 3.8f, 5.4f, 0.74f }, { -3.3f, 5.1f, 0.82f },
        { 5.2f, 3.4f, 0.38f }, { -5.8f, 0.8f, 0.42f },
        { -4.7f, -4.2f, 0.34f }, { 1.2f, -5.2f, 0.30f },
        { 6.8f, -1.4f, 0.33f }, { -0.4f, 6.2f, 0.31f },
        { 5.9f, -3.6f, 0.26f }, { -6.6f, -0.9f, 0.27f }
    };
    int rockCount = (int)(sizeof(rocks) / sizeof(rocks[0]));
    for (int i = 0; i < rockCount; i++)
    {
        float x = cx + rocks[i].dx;
        float z = cz + rocks[i].dz;
        float y = Terrain::SurfaceHeight(x, z);
        float r = rocks[i].r;
        Color body = (i % 3 == 0) ? rockLit : ((i % 2 == 0) ? rockA : rockB);
        DrawSphereEx({ x, y + r * 0.42f, z }, r, 8, 5, body);
        DrawSphereEx({ x + r * 0.55f, y + r * 0.24f, z + r * 0.25f }, r * 0.55f, 7, 4, rockB);
        DrawSphereEx({ x - r * 0.45f, y + r * 0.18f, z - r * 0.3f }, r * 0.4f, 6, 4, rockA);
    }

    // Dead plants: dry, bent stems with a few bare forks. They are drawn as
    // thin cylinders so they stay cheap and cast real sun shadows.
    for (int i = 0; i < 20; i++)
    {
        float angle = (float)i * 2.399f + 0.35f + CrashRand(i, 7u) * 0.5f;
        float radius = 5.3f + 2.1f * CrashRand(i, 11u);
        float x = cx + std::cos(angle) * radius;
        float z = cz + std::sin(angle) * radius;
        Vector3 spawn = ShipSpawnPoint();
        if (std::fabs(x - spawn.x) < 1.2f && std::fabs(z - spawn.z) < 1.5f)
            continue; // keep the player spawn clear
        float y = Terrain::SurfaceHeight(x, z);
        float h = 0.55f + 0.7f * CrashRand(i, 23u);
        Color stem = (i % 2 == 0) ? deadA : deadB;
        int stems = 3 + (int)(CrashRand(i, 31u) * 3.0f);
        for (int s = 0; s < stems; s++)
        {
            float a = CrashRand(i * 13 + s, 41u) * 2.0f * PI;
            float lean = 0.16f + 0.42f * CrashRand(i * 17 + s, 53u);
            float len = h * (0.55f + 0.6f * CrashRand(i * 19 + s, 61u));
            Vector3 base = { x + std::cos(a) * 0.06f, y, z + std::sin(a) * 0.06f };
            Vector3 mid = { base.x + std::cos(a) * lean * len * 0.5f, y + len * 0.58f, base.z + std::sin(a) * lean * len * 0.5f };
            Vector3 tip = { base.x + std::cos(a) * lean * len, y + len * 0.92f, base.z + std::sin(a) * lean * len };
            DrawCylinderEx(base, mid, 0.05f, 0.035f, 5, stem);
            DrawCylinderEx(mid, tip, 0.035f, 0.012f, 5, stem);
            // A small dry side twig.
            float a2 = a + 1.1f - 0.6f * CrashRand(i * 23 + s, 71u);
            Vector3 fork = { mid.x + std::cos(a2) * 0.22f, mid.y + 0.16f, mid.z + std::sin(a2) * 0.22f };
            DrawCylinderEx(mid, fork, 0.025f, 0.008f, 4, stem);
        }
    }

    // Small debris pieces scattered along the skid mark.
    if (!shadowPass)
    {
        for (int i = 0; i < 9; i++)
        {
            float d = Terrain::CrashRadius + 2.4f + CrashRand(i, 83u) * 7.0f;
            float side = (CrashRand(i, 97u) - 0.5f) * 3.2f;
            float x = cx + std::cos(-0.58f) * d - std::sin(-0.58f) * side;
            float z = cz + std::sin(-0.58f) * d + std::cos(-0.58f) * side;
            float y = Terrain::SurfaceHeight(x, z);
            float size = 0.12f + 0.18f * CrashRand(i, 101u);
            Color scrap = (i % 3 == 0) ? Color{ 62, 58, 56, 255 } : Color{ 148, 156, 170, 255 };
            DrawCube({ x, y + size * 0.45f, z }, size * 1.8f, size * 0.55f, size * 1.2f, scrap);
            DrawCubeWires({ x, y + size * 0.45f, z }, size * 1.8f, size * 0.55f, size * 1.2f, Color{ 58, 62, 72, 255 });
        }
    }
}

// The crashed ship. It sits tilted and nose-down in the crater: broken wing on
// the ground, torn hull panel, charred nose, dead engines and thin smoke.
static void DrawShipCrashed(bool shadowPass)
{
    const float cx = Terrain::CrashX;
    const float cz = Terrain::CrashZ;
    const float gy = Terrain::Height(cx, cz);
    const Color hull = { 190, 198, 210, 255 };
    const Color hullLight = { 224, 230, 238, 255 };
    const Color hullDark = { 76, 88, 106, 255 };
    const Color charred = { 54, 50, 48, 255 };
    const Color trim = { 186, 84, 46, 255 };
    const Color glass = { 72, 150, 190, 255 };
    const Color dirt = { 96, 68, 44, 255 };

    rlPushMatrix();
    rlTranslatef(cx, gy + 0.65f, cz);
    rlRotatef(26.0f, 0.0f, 1.0f, 0.0f);
    rlRotatef(-6.0f, 0.0f, 0.0f, 1.0f);
    rlRotatef(13.0f, 1.0f, 0.0f, 0.0f);

    // Main fuselage with panel rings, porthole windows and a faded stripe.
    DrawCylinderEx({ 0, 1.45f, -2.6f }, { 0, 1.55f, 3.0f }, 1.25f, 0.88f, 24, hull);
    DrawCylinderEx({ 0, 1.47f, -1.55f }, { 0, 1.49f, -1.25f }, 1.29f, 1.27f, 24, hullDark);
    DrawCylinderEx({ 0, 1.52f, 0.65f }, { 0, 1.53f, 0.95f }, 1.14f, 1.08f, 24, trim);
    // Dorsal spine plate along the top of the fuselage.
    DrawCube({ 0, 2.7f, -0.4f }, 0.55f, 0.16f, 3.6f, hullLight);
    DrawCube({ 0, 2.78f, -1.9f }, 0.35f, 0.12f, 0.9f, trim);
    DrawCube({ 0, 0.62f, -0.5f }, 1.5f, 0.45f, 3.4f, hullDark);
    DrawCubeWires({ 0, 0.62f, -0.5f }, 1.5f, 0.45f, 3.4f, Color{ 54, 60, 72, 255 });
    for (int k = 0; k < 4; k++)
    {
        float wz = -1.35f + (float)k * 0.82f;
        float hw = 1.21f - 0.08f * (float)k;
        Color win = (k == 2) ? charred : Color{ 126, 206, 238, 255 };
        DrawCube({ -hw, 1.92f, wz }, 0.12f, 0.32f, 0.48f, win);
        DrawCube({ hw, 1.92f, wz }, 0.12f, 0.32f, 0.48f, win);
        DrawCubeWires({ hw, 1.92f, wz }, 0.16f, 0.36f, 0.52f, hullDark);
    }

    // Torn hull panel on the broken wing side, showing dark ribs.
    DrawCube({ -0.95f, 1.78f, -1.85f }, 0.3f, 0.85f, 1.15f, charred);
    DrawCubeWires({ -0.95f, 1.78f, -1.85f }, 0.36f, 0.91f, 1.21f, hullDark);
    for (int k = 0; k < 3; k++)
        DrawCube({ -1.18f, 1.78f, -2.25f + (float)k * 0.4f }, 0.34f, 0.08f, 0.1f, hullLight);

    // Rear section, tail fin and stripe.
    DrawCylinderEx({ 0, 1.45f, -2.6f }, { 0, 1.5f, -4.3f }, 0.92f, 0.62f, 12, hullDark);
    DrawCube({ 0, 3.0f, -3.4f }, 0.18f, 1.85f, 1.55f, hull);
    DrawCubeWires({ 0, 3.0f, -3.4f }, 0.22f, 1.89f, 1.59f, hullDark);
    DrawCube({ 0, 3.95f, -3.95f }, 0.2f, 0.62f, 0.85f, trim);

    // Nose bent and buried in the crater floor, tip scorched.
    DrawCylinderEx({ 0, 1.45f, 2.4f }, { 0, 0.95f, 3.5f }, 0.88f, 0.58f, 16, hull);
    DrawCylinderEx({ 0, 0.95f, 3.5f }, { 0.15f, 0.28f, 4.9f }, 0.58f, 0.2f, 12, charred);
    DrawSphereEx({ 0.15f, 0.22f, 4.9f }, 0.28f, 8, 6, dirt);

    // Cockpit: dark frame, cracked glass and one bent frame bar.
    DrawCube({ 0, 2.28f, 0.85f }, 1.35f, 0.5f, 1.8f, hullDark);
    DrawSphereEx({ 0, 2.5f, 0.85f }, 0.68f, 12, 9, glass);
    DrawCubeWires({ 0, 2.45f, 0.85f }, 1.15f, 0.72f, 1.6f, hullDark);
    DrawCube({ 0, 2.98f, 0.15f }, 0.1f, 0.12f, 1.3f, hullDark);
    DrawCube({ 0.4f, 2.84f, 0.95f }, 0.1f, 0.1f, 0.9f, charred);

    // Two engine nacelles, charred at the nozzles.
    for (int side = -1; side <= 1; side += 2)
    {
        float ex = (float)side * 1.55f;
        DrawCylinderEx({ ex, 1.55f, -2.4f }, { ex, 1.55f, -4.4f }, 0.5f, 0.44f, 14, hullDark);
        DrawCylinderEx({ ex, 1.55f, -4.4f }, { ex, 1.55f, -4.55f }, 0.46f, 0.46f, 14, hullLight);
        DrawCylinderEx({ ex, 1.55f, -4.55f }, { ex, 1.55f, -4.75f }, 0.42f, 0.3f, 14, charred);
        DrawCube({ ex, 1.55f, -2.1f }, 0.5f, 0.25f, 0.9f, hullDark);
    }

    // One wing is still attached: swept tapered panels, dark top with an
    // orange leading edge and a tip fin.
    DrawCube({ 2.35f, 1.0f, -0.15f }, 1.1f, 0.20f, 1.9f, hullDark);
    DrawCube({ 3.5f, 1.04f, -0.35f }, 1.2f, 0.18f, 1.55f, hull);
    DrawCube({ 4.7f, 1.08f, -0.55f }, 1.2f, 0.16f, 1.15f, hullDark);
    DrawCube({ 2.35f, 1.12f, 0.72f }, 1.2f, 0.07f, 0.18f, trim);
    DrawCube({ 3.5f, 1.15f, 0.35f }, 1.2f, 0.06f, 0.16f, trim);
    DrawCube({ 5.35f, 1.6f, -0.9f }, 0.18f, 1.05f, 1.05f, trim);
    DrawCube({ 5.35f, 2.15f, -0.9f }, 0.2f, 0.14f, 1.1f, hullDark);
    DrawCube({ 3.0f, 1.12f, -0.6f }, 0.7f, 0.06f, 0.4f, charred);

    // Broken wing root: a dark gap and exposed spars.
    DrawCube({ -1.25f, 1.45f, 0.0f }, 0.55f, 0.35f, 1.7f, charred);
    for (int k = 0; k < 3; k++)
        DrawCube({ -1.45f, 1.45f, -0.55f + (float)k * 0.55f }, 0.7f, 0.1f, 0.12f, hullDark);

    // Bent landing strut and charred patch on the upper hull.
    DrawCube({ 0.9f, 0.4f, 1.4f }, 0.14f, 0.9f, 0.14f, hullDark);
    DrawCube({ 0.9f, 0.08f, 1.75f }, 0.5f, 0.12f, 0.6f, hullDark);
    DrawCube({ 0.35f, 2.25f, 2.0f }, 0.75f, 0.08f, 1.0f, charred);

    rlPopMatrix();

    // The broken-off wing lies on the crater floor beside the hull.
    rlPushMatrix();
    rlTranslatef(cx - 3.1f, gy + 0.24f, cz + 1.9f);
    rlRotatef(52.0f, 0.0f, 1.0f, 0.0f);
    rlRotatef(-14.0f, 0.0f, 0.0f, 1.0f);
    DrawCube({ 0, 0, 0 }, 2.7f, 0.18f, 1.6f, hull);
    DrawCubeWires({ 0, 0, 0 }, 2.74f, 0.22f, 1.64f, hullDark);
    DrawCube({ -1.5f, 0, 0 }, 0.3f, 0.12f, 1.5f, charred);
    DrawCube({ 0.25f, 0.12f, 0.56f }, 2.0f, 0.06f, 0.22f, trim);
    DrawCube({ 1.2f, 0.48f, 0.0f }, 0.18f, 0.9f, 1.05f, trim);
    DrawCube({ 1.2f, 0.95f, 0.0f }, 0.2f, 0.14f, 1.1f, hullDark);
    DrawCube({ -0.75f, 0.19f, -0.38f }, 0.9f, 0.14f, 0.62f, hullLight);
    // Torn metal fingers at the break.
    for (int k = 0; k < 3; k++)
        DrawCube({ -1.34f, 0.02f, -0.48f + (float)k * 0.48f }, 0.4f, 0.1f, 0.12f, hullDark);
    rlPopMatrix();

    // Thin smoke above the wreck. It is skipped in the shadow pass so the
    // drifting puffs do not move the sun shadow every frame.
    if (!shadowPass)
    {
        float now = (float)GetTime();
        // Flush the solid batch first: the ship and its ground are still in
        // this batch, and they must write depth. (When the mask was turned
        // off first, the terrain drawn later covered parts of the ship.)
        rlDrawRenderBatchActive();
        rlDisableDepthMask();
        BeginBlendMode(BLEND_ALPHA);
        for (int i = 0; i < 6; i++)
        {
            float t = now * 0.22f + (float)i * 0.45f;
            float rise = 2.0f + (float)i * 0.62f + 0.14f * std::sin(now * 1.2f + i);
            float sway = std::sin(t + (float)i * 1.3f) * 0.4f;
            float px = cx + 0.15f + sway;
            float pz = cz - 3.1f + sway * 0.6f;
            float py = gy + 4.0f + rise;
            int alpha = 26 - i * 4;
            if (alpha < 4) alpha = 4;
            DrawSphereEx({ px, py, pz }, 0.26f + (float)i * 0.10f, 8, 6, Color{ 150, 148, 144, (unsigned char)alpha });
        }
        rlDrawRenderBatchActive();
        EndBlendMode();
        rlEnableDepthMask();
    }
}

static void DrawWorld(const Game& game, const Camera3D& camera, float aspect, bool shadowPass = false, Vector3 shadowCenter = { 0.0f, 0.0f, 0.0f })
{
    // Culling keeps the frame fast. In the normal pass an object is skipped
    // when it is behind the player, far out of view, or far away. In the sun
    // shadow pass the camera is the sun, so the test is a round area around
    // the player instead. That way every object that can cast a shadow into
    // the map is drawn, whichever way the player looks.
    const float SHADOW_CULL = 98.0f;
    const float VIEW_DISTANCE = 170.0f;
    auto Visible = [&](Vector3 point, float radius) -> bool {
        if (shadowPass)
        {
            float dx = point.x - shadowCenter.x;
            float dz = point.z - shadowCenter.z;
            float r = SHADOW_CULL + radius;
            return dx * dx + dz * dz <= r * r;
        }
        float dx = point.x - camera.position.x;
        float dz = point.z - camera.position.z;
        float r = VIEW_DISTANCE + radius;
        if (dx * dx + dz * dz > r * r)
            return false;
        return InViewCone(camera, point, radius, aspect);
    };

    for (const auto& box : game.boulders)
    {
        if (box.fixed)
            continue; // hidden hitboxes of the ship and rim rocks; the crash site draws them
        if (!Visible(box.center, box.tree ? 5.0f : Vector3Length(box.halfSize) + 0.5f))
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

    // The crashed ship, its impact crater, rim rocks and dead plants.
    {
        if (Visible({ Terrain::CrashX, game.player.position.y + 1.5f, Terrain::CrashZ }, 12.0f))
        {
            DrawCrashGround(shadowPass);
            DrawCrashDecor(shadowPass);
            DrawShipCrashed(shadowPass);
        }
    }

    // Other players in a shared world.
    for (const auto& remote : game.remotePlayers)
    {
        unsigned int h = 2166136261u;
        for (unsigned char c : remote.uid) h = (h ^ c) * 16777619u;
        Color body = Color{ (unsigned char)(80 + (h & 127)), (unsigned char)(90 + ((h >> 8) & 127)), (unsigned char)(110 + ((h >> 16) & 127)), 255 };
        Vector3 p = remote.position;
        if (!Visible({ p.x, p.y + 0.3f, p.z }, 1.8f))
            continue;
        if (remote.dead)
        {
            // Lying on the ground, waiting for a Medkit revive.
            DrawCube({ p.x, p.y - 0.55f, p.z }, 0.9f, 0.35f, 0.5f, Color{ 96, 100, 116, 255 });
            DrawCubeWires({ p.x, p.y - 0.55f, p.z }, 0.9f, 0.35f, 0.5f, Color{ 220, 80, 80, 255 });
            DrawCube({ p.x + 0.62f, p.y - 0.52f, p.z }, 0.42f, 0.38f, 0.42f, Color{ 200, 180, 160, 255 });
            continue;
        }
        DrawCube({ p.x, p.y, p.z }, 0.5f, 0.9f, 0.4f, body);
        DrawCubeWires({ p.x, p.y, p.z }, 0.5f, 0.9f, 0.4f, RAYWHITE);
        DrawCube({ p.x, p.y + 0.68f, p.z }, 0.46f, 0.46f, 0.46f, Color{ 238, 205, 175, 255 });
        DrawCube({ p.x, p.y - 0.66f, p.z }, 0.42f, 0.55f, 0.36f, Color{ 50, 60, 92, 255 });
    }

    for (const auto& fire : game.campfires)
    {
        if (!Visible(fire.position, 2.5f))
            continue;
        DrawCampfire(fire);
    }

    for (const auto& rock : game.rocks)
    {
        if (!Visible(rock.position, 1.6f))
            continue;
        DrawRockItem(rock);
    }

    for (const auto& stick : game.sticks)
    {
        if (!Visible(stick.position, 2.4f))
            continue;
        DrawStickItem(stick);
    }

    for (const auto& plant : game.plants)
    {
        if (!Visible(plant.position, 2.2f))
            continue;
        DrawPlantItem(plant);
    }

    for (const auto& food : game.foods)
    {
        if (!Visible(food.position, 1.2f))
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

    // The sun lights the land and its rays cast the shadows. The shadow map
    // is drawn first, from the sun's point of view: everything solid writes
    // the depth where a sun ray first hits it.
    Vector3 sunDir = Sky::SunDirection(game.worldTime);
    float sunStrength = Sky::SunStrength(game.worldTime);
    Terrain::UpdateSunLight(sunDir, sunStrength, Sky::SunColor(game.worldTime));
    if (SunLight::BeginShadowPass(sunDir, game.player.position, sunStrength, screenWidth, screenHeight))
    {
        // Casters first, then the land, then flush the batches inside
        // EndShadowPass while the depth shader is still active.
        DrawWorld(game, SunLight::ShadowCamera(), 1.0f, true, game.player.position);
        Terrain::DrawDepth(SunLight::DepthShader());
        // Moons in front of the sun also block the sun light, so a solar
        // eclipse makes a shadow on the land.
        Sky::DrawEclipseCasters(game.worldTime, game.player.position);
        SunLight::EndShadowPass();
    }

    BeginMode3D(camera);

    // The scene shader checks every pixel against the shadow map, so a point
    // is dark only where a sun ray really is blocked.
    SunLight::BeginScene(sunDir, sunStrength);

    DrawWorld(game, camera, aspect);

    DrawTerrainMesh();
    SunLight::EndScene();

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

    // Low health: the screen slowly turns red and pulses in time with the
    // heartbeat. main.cpp reads the same phase to zoom and blur the frame.
    {
        float severity = LowHealthSeverity(game.player);
        if (severity > 0.001f && !game.player.dead)
        {
            float pulse = HeartbeatPulse(game.player.heartPhase);
            float alpha = (20.0f + 105.0f * pulse) * severity;
            DrawRectangle(0, 0, screenWidth, screenHeight, Color{ 170, 8, 10, (unsigned char)std::min(255.0f, alpha) });
            int band = (int)(90.0f + 150.0f * severity);
            for (int i = 0; i < 3; i++)
            {
                int w = band * (3 - i) / 3;
                unsigned char a = (unsigned char)std::min(255.0f, (45.0f + 75.0f * pulse) * severity * (0.35f + 0.25f * i));
                Color edge = { 90, 0, 0, a };
                Color clear = { 90, 0, 0, 0 };
                DrawRectangleGradientH(0, 0, w, screenHeight, edge, clear);
                DrawRectangleGradientH(screenWidth - w, 0, w, screenHeight, clear, edge);
                DrawRectangleGradientV(0, 0, screenWidth, w, edge, clear);
                DrawRectangleGradientV(0, screenHeight - w, screenWidth, w, clear, edge);
            }
        }
    }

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
        int clockW = MeasureText(clockText, 28);
        int clockX = screenWidth - clockW - 32;
        DrawRectangleRounded(Rectangle{ (float)(clockX - 18), 16.0f, (float)(clockW + 36), 50.0f }, 0.3f, 8, Color{ 16, 22, 40, 185 });
        DrawText(clockText, clockX + 2, 27, 28, Color{ 0, 0, 0, 200 });
        DrawText(clockText, clockX, 25, 28, Color{ 232, 240, 252, 255 });
    }

    if (game.messageTimer > 0.0f && !game.message.empty())
    {
        int textWidth = MeasureText(game.message.c_str(), 28);
        int boxX = screenWidth / 2 - textWidth / 2 - 22;
        int boxY = 92;
        DrawRectangleRounded(Rectangle{ (float)boxX, (float)boxY, (float)(textWidth + 44), 54.0f }, 0.25f, 8, Color{ 20, 26, 44, 225 });
        DrawRectangleRoundedLinesEx(Rectangle{ (float)boxX, (float)boxY, (float)(textWidth + 44), 54.0f }, 0.25f, 8, 2.0f, Color{ 130, 160, 220, 255 });
        DrawText(game.message.c_str(), screenWidth / 2 - textWidth / 2, boxY + 11, 28, RAYWHITE);
    }

    // Co-op hint: hold E near another player to revive them with a Medkit or
    // bandage their bleeding. The hold progress bar sits under the crosshair.
    if (!game.player.dead)
    {
        RemotePlayer* target = NearestCoopTarget(const_cast<Game&>(game), 3.5f);
        float needed = 1.0f;
        int kind = CoopActionFor(game, target, &needed);
        std::string hint;
        Color hintColor = Color{ 255, 228, 150, 255 };
        if (kind == 1)
        {
            int left = (int)std::ceil(10.0f - target->deadAge);
            if (left < 0) left = 0;
            hint = "Hold E with a Medkit to revive " + target->name + " (" + std::to_string(left) + "s left)";
        }
        else if (kind == 2)
        {
            hint = "Hold E with a Bandage to heal " + target->name;
            hintColor = Color{ 175, 240, 180, 255 };
        }
        else if (target && target->dead)
        {
            hint = target->name + " is down. A Medkit can revive them within 10 seconds of death.";
            hintColor = Color{ 255, 170, 160, 255 };
        }
        if (!hint.empty())
        {
            int w = MeasureText(hint.c_str(), 26);
            DrawText(hint.c_str(), screenWidth / 2 - w / 2 + 2, screenHeight / 2 + 122, 26, BLACK);
            DrawText(hint.c_str(), screenWidth / 2 - w / 2, screenHeight / 2 + 120, 26, hintColor);
        }
        if (game.holdProgress > 0.0f && game.holdKind != 0)
        {
            float frac = game.holdNeeded > 0.0f ? std::min(1.0f, game.holdProgress / game.holdNeeded) : 0.0f;
            int bw = 380, bh = 18, bx = screenWidth / 2 - bw / 2, by = screenHeight / 2 + 168;
            DrawRectangleRounded(Rectangle{ (float)(bx - 3), (float)(by - 3), (float)(bw + 6), (float)(bh + 6) }, 0.4f, 8, Color{ 10, 14, 24, 225 });
            DrawRectangleRounded(Rectangle{ (float)bx, (float)by, (float)(bw * frac), (float)bh }, 0.4f, 8, Color{ 120, 215, 150, 255 });
            DrawRectangleRoundedLinesEx(Rectangle{ (float)bx, (float)by, (float)bw, (float)bh }, 0.4f, 8, 2.0f, RAYWHITE);
            int lw = MeasureText(game.holdLabel.c_str(), 26);
            DrawText(game.holdLabel.c_str(), screenWidth / 2 - lw / 2 + 2, by - 32, 26, BLACK);
            DrawText(game.holdLabel.c_str(), screenWidth / 2 - lw / 2, by - 34, 26, RAYWHITE);
        }
    }

    if (game.player.bleeding)
    {
        const char* warn = "BLEEDING - press F with a bandage, or hold E near a friend";
        int w = MeasureText(warn, 26);
        DrawText(warn, screenWidth / 2 - w / 2 + 2, screenHeight / 2 + 62, 26, BLACK);
        DrawText(warn, screenWidth / 2 - w / 2, screenHeight / 2 + 60, 26, Color{ 255, 95, 85, 255 });
    }

    DrawCrosshair(screenWidth, screenHeight, WHITE);
}

// World system implementation
namespace fs = std::filesystem;

static std::string GetWorldsPath()
{
    fs::path appDirectory = GetApplicationDirectory();
    // The launcher keeps every game version in Game\\versions\\<version>.
    // All versions share one worlds folder (Game\\worlds), so old worlds are
    // never lost when a version is added or removed.
    if (appDirectory.parent_path().filename() == "versions")
        return (appDirectory.parent_path().parent_path() / "worlds").string();
    return (appDirectory / "worlds").string();
}

bool IsOldWorldVersion(const std::string& savedVersion)
{
    return savedVersion != Styles::game_version;
}

std::string WorldVersionLabel(const std::string& savedVersion)
{
    return savedVersion.empty() ? std::string("an older version") : savedVersion;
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

            // Read friends allowed and game_version from world file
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
                    }
                    else if (type == "game_version")
                    {
                        std::string version;
                        std::getline(iss, version);
                        size_t start = version.find_first_not_of(" \t\r");
                        if (start == std::string::npos) version.clear();
                        else
                        {
                            size_t end = version.find_last_not_of(" \t\r");
                            version = version.substr(start, end - start + 1);
                        }
                        world.gameVersion = version;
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

    // Version that saved this world. Change Styles::game_version to update it.
    file << "game_version " << Styles::game_version << "\n";

    // Write player position
    file << "player " << game.player.position.x << " " << game.player.position.y << " " << game.player.position.z << "\n";

    // Write friends allowed
    file << "friends " << (game.friendsAllowed ? 1 : 0) << "\n";

    // Survival stats
    file << "survival " << game.player.hunger << " " << game.player.thirst << " " << game.player.health << "\n";
    // Death and bleeding are saved, so a dead player is still dead after a rejoin.
    file << "dead " << (game.player.dead ? 1 : 0) << "\n";
    file << "bleeding " << (game.player.bleeding ? 1 : 0) << " " << game.player.bleedTimer << "\n";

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
    game.worldGameVersion.clear();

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

        if (type == "game_version")
        {
            std::string version;
            std::getline(iss, version);
            size_t start = version.find_first_not_of(" \t\r");
            if (start == std::string::npos) version.clear();
            else
            {
                size_t end = version.find_last_not_of(" \t\r");
                version = version.substr(start, end - start + 1);
            }
            game.worldGameVersion = version;
        }
        else if (type == "player")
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
                if (std::isfinite(health)) game.player.health = std::clamp(health, 0.0f, game.player.maxHealth);
            }
        }
        else if (type == "dead")
        {
            int deadValue = 0;
            iss >> deadValue;
            game.player.dead = (deadValue != 0);
        }
        else if (type == "bleeding")
        {
            int bleedValue = 0;
            float timer = 0.0f;
            if (iss >> bleedValue)
            {
                game.player.bleeding = (bleedValue != 0);
                if (iss >> timer && std::isfinite(timer))
                    game.player.bleedTimer = std::clamp(timer, 0.0f, 120.0f);
                game.player.bleedTick = 0.0f;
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

    if (game.player.dead)
    {
        game.player.health = 0.0f;
        game.player.bleeding = false;
        game.player.heartPhase = 0.0f;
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
