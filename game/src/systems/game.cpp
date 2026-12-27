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
static const float EXPLORE_RADIUS = 26.0f; // world units around the player shown on the map
static const float GRID_SIZE = 100.0f;
static const float ROCK_SIZE = 0.9f;
static const float STICK_WIDTH = 0.8f;
static const float STICK_DEPTH = 0.35f;
static const float STICK_HEIGHT = 0.35f;
static const float PLANT_SIZE = 1.0f;
static const Color ROCK_COLOR = Color{ 140, 140, 140, 255 };
static const Color STICK_COLOR = Color{ 139, 69, 19, 255 };
static const Color ROCK_OUTLINE_COLOR = DARKGRAY;
static const Color STICK_OUTLINE_COLOR = DARKBROWN;
static const Color PLANT_STEM_COLOR = Color{ 101, 67, 33, 255 };
static const Color PLANT_LEAF_COLOR = Color{ 34, 139, 34, 255 };
static const Color PLANT_LEAF_OUTLINE = DARKGREEN;
static const float PLAYER_MODEL_WIDTH = 0.3f;
static const float PLAYER_MODEL_HEIGHT = 1.8f;
static const float PLAYER_MODEL_DEPTH = 0.3f;
static std::string FmtCoord(float value);

// Boulders are large static world obstacles (bigger rocks, not pickable)
static const float BOULDER_HALF = 1.2f;

// Per-axis half-extents of an item, used for accurate collision/placement.
static Vector3 GetItemHalfExtents(ItemType type)
{
    switch (type)
    {
        case ItemType::Rock:  return { ROCK_SIZE / 2.0f, ROCK_SIZE / 2.0f, ROCK_SIZE / 2.0f };
        case ItemType::Stick: return { STICK_WIDTH / 2.0f, STICK_HEIGHT / 2.0f, STICK_DEPTH / 2.0f };
        case ItemType::Plant: return { PLANT_SIZE / 2.0f, PLANT_SIZE / 2.0f, PLANT_SIZE / 2.0f };
        case ItemType::Campfire: return { 0.35f, 0.15f, 0.35f };
        case ItemType::Pickaxe: return { 0.4f, 0.1f, 0.1f };
        case ItemType::Block: return { 0.5f, 0.5f, 0.5f };
        default:              return { ROCK_SIZE / 2.0f, ROCK_SIZE / 2.0f, ROCK_SIZE / 2.0f };
    }
}

static std::vector<Item> MakeRocks()
{
    const float half = ROCK_SIZE / 2.0f;
    return {
        { ItemType::Rock, {  2.0f, GetTerrainHeight(2.0f, 1.0f) + half,  1.0f }, { 0.0f, 0.0f, 0.0f }, 2.0f, true },
        { ItemType::Rock, { -2.5f, GetTerrainHeight(-2.5f, 2.0f) + half,  2.0f }, { 0.0f, 0.0f, 0.0f }, 2.0f, true },
        { ItemType::Rock, {  1.0f, GetTerrainHeight(1.0f, -3.0f) + half, -3.0f }, { 0.0f, 0.0f, 0.0f }, 2.0f, true },
        { ItemType::Rock, {  4.0f, GetTerrainHeight(4.0f, -1.0f) + half, -1.0f }, { 0.0f, 0.0f, 0.0f }, 2.0f, true },
        { ItemType::Rock, { -4.0f, GetTerrainHeight(-4.0f, -3.0f) + half, -3.0f }, { 0.0f, 0.0f, 0.0f }, 2.0f, true },
        { ItemType::Rock, {  0.0f, GetTerrainHeight(0.0f, 4.0f) + half,  4.0f }, { 0.0f, 0.0f, 0.0f }, 2.0f, true },
        { ItemType::Rock, {  3.5f, GetTerrainHeight(3.5f, 3.5f) + half,  3.5f }, { 0.0f, 0.0f, 0.0f }, 2.0f, true },
        { ItemType::Rock, { -1.5f, GetTerrainHeight(-1.5f, 5.0f) + half,  5.0f }, { 0.0f, 0.0f, 0.0f }, 2.0f, true },
        { ItemType::Rock, {  8.0f, GetTerrainHeight(8.0f, -6.0f) + half, -6.0f }, { 0.0f, 0.0f, 0.0f }, 2.0f, true },
        { ItemType::Rock, { -9.0f, GetTerrainHeight(-9.0f, 7.0f) + half,  7.0f }, { 0.0f, 0.0f, 0.0f }, 2.0f, true },
        { ItemType::Rock, { 10.0f, GetTerrainHeight(10.0f, 10.0f) + half, 10.0f }, { 0.0f, 0.0f, 0.0f }, 2.0f, true },
        { ItemType::Rock, { -12.0f, GetTerrainHeight(-12.0f, 12.0f) + half, 12.0f }, { 0.0f, 0.0f, 0.0f }, 2.0f, true }
    };
}

static std::vector<Item> MakeSticks()
{
    const float halfH = STICK_HEIGHT / 2.0f;
    return {
        { ItemType::Stick, { -2.0f, GetTerrainHeight(-2.0f, 1.0f) + halfH,  1.0f }, { 0.0f, 0.0f, 0.0f }, 0.5f, true },
        { ItemType::Stick, {  2.5f, GetTerrainHeight(2.5f, 2.0f) + halfH,  2.0f }, { 0.0f, 0.0f, 0.0f }, 0.5f, true },
        { ItemType::Stick, { -1.0f, GetTerrainHeight(-1.0f, -3.0f) + halfH, -3.0f }, { 0.0f, 0.0f, 0.0f }, 0.5f, true },
        { ItemType::Stick, { -4.0f, GetTerrainHeight(-4.0f, -1.0f) + halfH, -1.0f }, { 0.0f, 0.0f, 0.0f }, 0.5f, true },
        { ItemType::Stick, {  4.0f, GetTerrainHeight(4.0f, 3.0f) + halfH,  3.0f }, { 0.0f, 0.0f, 0.0f }, 0.5f, true },
        { ItemType::Stick, {  0.0f, GetTerrainHeight(0.0f, -4.0f) + halfH, -4.0f }, { 0.0f, 0.0f, 0.0f }, 0.5f, true },
        { ItemType::Stick, { -6.0f, GetTerrainHeight(-6.0f, -7.0f) + halfH, -7.0f }, { 0.0f, 0.0f, 0.0f }, 0.5f, true },
        { ItemType::Stick, {  7.0f, GetTerrainHeight(7.0f, 8.0f) + halfH,  8.0f }, { 0.0f, 0.0f, 0.0f }, 0.5f, true }
    };
}

static std::vector<Item> MakePlants()
{
    const float half = PLANT_SIZE / 2.0f;
    return {
        { ItemType::Plant, {  4.0f, GetTerrainHeight(4.0f, 8.0f) + half,  8.0f }, { 0.0f, 0.0f, 0.0f }, 1.0f, true },
        { ItemType::Plant, { -5.0f, GetTerrainHeight(-5.0f, -4.0f) + half, -4.0f }, { 0.0f, 0.0f, 0.0f }, 1.0f, true },
        { ItemType::Plant, {  8.0f, GetTerrainHeight(8.0f, -5.0f) + half, -5.0f }, { 0.0f, 0.0f, 0.0f }, 1.0f, true },
        { ItemType::Plant, { -8.0f, GetTerrainHeight(-8.0f, 9.0f) + half,  9.0f }, { 0.0f, 0.0f, 0.0f }, 1.0f, true },
        { ItemType::Plant, { 10.0f, GetTerrainHeight(10.0f, 10.0f) + half, 10.0f }, { 0.0f, 0.0f, 0.0f }, 1.0f, true },
        { ItemType::Plant, { -12.0f, GetTerrainHeight(-12.0f, -12.0f) + half, -12.0f }, { 0.0f, 0.0f, 0.0f }, 1.0f, true }
    };
}

void ResetPlayer(Player& player)
{
    float startY = GetTerrainHeight(0.0f, 40.0f) + 1.0f;
    player.position = { 0.0f, startY, 40.0f };
    player.velocity = { 0.0f, 0.0f, 0.0f };
    player.yaw = PI;
    player.pitch = 0.0f;
    player.onGround = true;
    player.stamina = player.maxStamina;
    player.timeSinceSprintEnded = 0.0f;
    player.mass = 1.0f;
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

static void GenerateTrees(Game& game)
{
    unsigned int state = 20261227u;
    auto next = [&state]() { state = state * 1664525u + 1013904223u; return state; };
    int placed = 0;
    for (int attempt = 0; attempt < 800 && placed < 80; attempt++)
    {
        float x = ((float)(next() % 20001) / 20000.0f * 2.0f - 1.0f) * (Terrain::Limit - 8.0f);
        float z = ((float)(next() % 20001) / 20000.0f * 2.0f - 1.0f) * (Terrain::Limit - 8.0f);
        if (std::fabs(x) < 7.0f && std::fabs(z - 40.0f) < 7.0f)
            continue; // keep the spawn point clear
        float ground = Terrain::Height(x, z);
        if (ground < Terrain::WaterLevel + 0.8f)
            continue;
        bool blocked = false;
        for (const auto& box : game.boulders)
        {
            float dx = box.center.x - x, dz = box.center.z - z;
            if (dx * dx + dz * dz < 16.0f) { blocked = true; break; }
        }
        if (!blocked)
        {
            auto nearItem = [&](const std::vector<Item>& items) {
                for (const auto& item : items)
                {
                    float dx = item.position.x - x, dz = item.position.z - z;
                    if (dx * dx + dz * dz < 6.25f) return true;
                }
                return false;
            };
            if (nearItem(game.rocks) || nearItem(game.sticks) || nearItem(game.plants))
                blocked = true;
        }
        if (blocked)
            continue;
        BoxCollider tree;
        tree.center = { x, ground + 1.3f, z };
        tree.halfSize = { 0.35f, 1.3f, 0.35f };
        tree.tree = true;
        game.boulders.push_back(tree);
        placed++;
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

    game.rocks = MakeRocks();
    game.sticks = MakeSticks();
    game.plants = MakePlants();
    GenerateTrees(game);
}

void InitGame(Game& game)
{
    game.state = GameState::MainMenu;
    game.running = true;
    game.cursorHidden = false;

    Terrain::Generate(1337u);
    ResetWorld(game);
}

enum class ItemTypeKind { Rock, Stick, Plant, Boulder };

struct ItemHit
{
    bool hit = false;
    ItemTypeKind type;
    int index;
    float distance;
    Vector3 point;
    Vector3 normal;
};

static ItemHit RaycastItem(const Game& game)
{
    ItemHit result;
    float closestDistance = PICKUP_RANGE;

    Vector3 rayOrigin = { game.player.position.x, game.player.position.y + CAMERA_EYE_HEIGHT, game.player.position.z };
    Vector3 rayDir = {
        std::cos(game.player.pitch) * std::sin(game.player.yaw),
        std::sin(game.player.pitch),
        std::cos(game.player.pitch) * std::cos(game.player.yaw)
    };
    Ray ray = { rayOrigin, rayDir };

    float halfRockSize = ROCK_SIZE / 2.0f;
    for (int i = 0; i < (int)game.rocks.size(); i++)
    {
        Vector3 boxCenter = game.rocks[i].position;
        BoundingBox box = {
            { boxCenter.x - halfRockSize, boxCenter.y - halfRockSize, boxCenter.z - halfRockSize },
            { boxCenter.x + halfRockSize, boxCenter.y + halfRockSize, boxCenter.z + halfRockSize }
        };
        RayCollision collision = GetRayCollisionBox(ray, box);
        if (collision.hit && collision.distance < closestDistance)
        {
            closestDistance = collision.distance;
            result.hit = true;
            result.type = ItemTypeKind::Rock;
            result.index = i;
            result.distance = collision.distance;
            result.point = collision.point;
            result.normal = collision.normal;
        }
    }

    float halfStickWidth = STICK_WIDTH / 2.0f;
    float halfStickHeight = STICK_HEIGHT / 2.0f;
    float halfStickDepth = STICK_DEPTH / 2.0f;
    for (int i = 0; i < (int)game.sticks.size(); i++)
    {
        Vector3 boxCenter = game.sticks[i].position;
        BoundingBox box2 = {
            { boxCenter.x - halfStickWidth, boxCenter.y - halfStickHeight, boxCenter.z - halfStickDepth },
            { boxCenter.x + halfStickWidth, boxCenter.y + halfStickHeight, boxCenter.z + halfStickDepth }
        };
        RayCollision collision = GetRayCollisionBox(ray, box2);
        if (collision.hit && collision.distance < closestDistance)
        {
            closestDistance = collision.distance;
            result.hit = true;
            result.type = ItemTypeKind::Stick;
            result.index = i;
            result.distance = collision.distance;
            result.point = collision.point;
            result.normal = collision.normal;
        }
    }

    float halfPlantSize = PLANT_SIZE / 2.0f;
    for (int i = 0; i < (int)game.plants.size(); i++)
    {
        Vector3 boxCenter = game.plants[i].position;
        BoundingBox box2 = {
            { boxCenter.x - halfPlantSize, boxCenter.y - halfPlantSize, boxCenter.z - halfPlantSize },
            { boxCenter.x + halfPlantSize, boxCenter.y + halfPlantSize, boxCenter.z + halfPlantSize }
        };
        RayCollision collision = GetRayCollisionBox(ray, box2);
        if (collision.hit && collision.distance < closestDistance)
        {
            closestDistance = collision.distance;
            result.hit = true;
            result.type = ItemTypeKind::Plant;
            result.index = i;
            result.distance = collision.distance;
            result.point = collision.point;
            result.normal = collision.normal;
        }
    }

    // Raycast against boulders (so items can be placed on them)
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
            result.index = i;
            result.distance = collision.distance;
            result.point = collision.point;
            result.normal = collision.normal;
        }
    }

    return result;
}

static void TryPickupItem(Game& game)
{
    if (!ActionPressed(GameAction::Interact))
        return;

    ItemHit hit = RaycastItem(game);
    if (!hit.hit)
        return;

    // In a joined world the host owns the items. Ask first; the host's event
    // removes the item and adds it to this player's bag.
    bool remoteClient = game.mpConnected && !game.hostingWorld;
    if (remoteClient)
    {
        if (!InventoryHasRoom(game.inventory, 1))
        {
            ShowGameMessage(game, "Your bag is full.");
            return;
        }
        if (hit.type == ItemTypeKind::Rock || hit.type == ItemTypeKind::Stick || hit.type == ItemTypeKind::Plant)
        {
            int kind = hit.type == ItemTypeKind::Rock ? 1 : hit.type == ItemTypeKind::Stick ? 2 : 3;
            Vector3 pos = hit.type == ItemTypeKind::Rock ? game.rocks[hit.index].position
                : hit.type == ItemTypeKind::Stick ? game.sticks[hit.index].position
                : game.plants[hit.index].position;
            MultiplayerLocalEvent(game, "PICK|" + std::to_string(kind) + "|" + FmtCoord(pos.x) + "|" + FmtCoord(pos.y) + "|" + FmtCoord(pos.z));
        }
        return;
    }

    if (hit.type == ItemTypeKind::Rock)
    {
        if (TryAddRock(game.inventory, 1))
        {
            Vector3 pos = game.rocks[hit.index].position;
            game.rocks.erase(game.rocks.begin() + hit.index);
            AudioPlay(GameSound::Pickup);
            MultiplayerLocalEvent(game, "PICK|1|" + FmtCoord(pos.x) + "|" + FmtCoord(pos.y) + "|" + FmtCoord(pos.z));
        }
    }
    else if (hit.type == ItemTypeKind::Stick)
    {
        if (TryAddStick(game.inventory, 1))
        {
            Vector3 pos = game.sticks[hit.index].position;
            game.sticks.erase(game.sticks.begin() + hit.index);
            AudioPlay(GameSound::Pickup);
            MultiplayerLocalEvent(game, "PICK|2|" + FmtCoord(pos.x) + "|" + FmtCoord(pos.y) + "|" + FmtCoord(pos.z));
        }
    }
    else if (hit.type == ItemTypeKind::Plant)
    {
        if (TryAddPlant(game.inventory, 1))
        {
            Vector3 pos = game.plants[hit.index].position;
            game.plants.erase(game.plants.begin() + hit.index);
            AudioPlay(GameSound::Pickup);
            MultiplayerLocalEvent(game, "PICK|3|" + FmtCoord(pos.x) + "|" + FmtCoord(pos.y) + "|" + FmtCoord(pos.z));
        }
    }
}

struct AimHit
{
    bool hit = false;
    bool water = false;
    Vector3 point = { 0.0f, 0.0f, 0.0f };
    Vector3 normal = { 0.0f, 1.0f, 0.0f };
    float distance = 0.0f;
};

static Vector3 PlayerEye(const Game& game)
{
    return { game.player.position.x, game.player.position.y + CAMERA_EYE_HEIGHT, game.player.position.z };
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
    for (const auto& item : game.rocks) TestBox(item.position, GetItemHalfExtents(ItemType::Rock));
    for (const auto& item : game.sticks) TestBox(item.position, GetItemHalfExtents(ItemType::Stick));
    for (const auto& item : game.plants) TestBox(item.position, GetItemHalfExtents(ItemType::Plant));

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

    AimHit hit = RaycastAim(game, 12.0f);
    Vector3 origin = PlayerEye(game);
    Vector3 dir = PlayerLookDir(game);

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
        p.position = cell;
        p.valid = true;
        return p;
    }

    // Loose items (Rock, Stick, Plant): rest on the aim surface or drop ahead.
    Vector3 spawn = AimSpawnPosition(game, type, hit);
    Vector3 half = GetItemHalfExtents(type);
    auto IsValid = [&](const Vector3& pos) -> bool {
        if (std::fabs(pos.x) > Terrain::Limit - 0.25f || std::fabs(pos.z) > Terrain::Limit - 0.25f) return false;
        if (AABBIntersects(pos, half, game.player.position, PLAYER_HALF_SIZE)) return false;
        for (const auto& r : game.rocks)
            if (AABBIntersects(pos, half, r.position, GetItemHalfExtents(ItemType::Rock))) return false;
        for (const auto& s : game.sticks)
            if (AABBIntersects(pos, half, s.position, GetItemHalfExtents(ItemType::Stick))) return false;
        for (const auto& pl : game.plants)
            if (AABBIntersects(pos, half, pl.position, GetItemHalfExtents(ItemType::Plant))) return false;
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

    int kind = 0;
    if (type == ItemType::Rock) kind = 1;
    else if (type == ItemType::Stick) kind = 2;
    else if (type == ItemType::Plant) kind = 3;
    if (kind == 0)
        return;

    ConsumeOne();
    if (!remoteClient)
    {
        Item item;
        item.type = type;
        item.position = pos;
        item.velocity = { 0.0f, 0.0f, 0.0f };
        item.mass = (type == ItemType::Rock) ? 2.0f : (type == ItemType::Plant ? 1.0f : 0.5f);
        item.onGround = false;
        if (kind == 1) game.rocks.push_back(item);
        else if (kind == 2) game.sticks.push_back(item);
        else game.plants.push_back(item);
        AudioPlay(GameSound::Place);
    }
    MultiplayerLocalEvent(game, "DROP|" + std::to_string(kind) + "|" + FmtCoord(pos.x) + "|" + FmtCoord(pos.y) + "|" + FmtCoord(pos.z));
}

static void UpdateItemPhysics(Item& item, const std::vector<BoxCollider>& boxes, std::vector<Item>& allRocks, std::vector<Item>& allSticks, std::vector<Item>& allPlants, float dt)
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
}

void UpdateGameplay(Game& game, int screenWidth, int screenHeight)
{
    float dt = GetFrameTime();

    // Lock camera when inventory is active (storage open)
    bool lockCamera = game.inventory.storageOpen || game.inventory.isHolding;
    UpdatePlayerMovement(game.player, game.boulders, game.rocks, game.sticks, game.plants, lockCamera);
    RevealExplored(game, game.player.position.x, game.player.position.z, EXPLORE_RADIUS);
    UpdateInventoryInput(game.inventory, screenWidth, screenHeight);
    UpdateSelectedItemInput(game.inventory);
    TryPickupItem(game);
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
            if (hit.hit && hit.type == ItemTypeKind::Boulder)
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
                if (isTree ? TryAddStick(game.inventory, 2) : TryAddRock(game.inventory, 2))
                {
                    game.boulders.erase(game.boulders.begin() + hit.index);
                    if (isTree)
                    {
                        game.removedTrees.push_back(target.center);
                        ShowGameMessage(game, "Tree chopped: +2 Sticks");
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

    // Update item physics (gravity and collision)
    for (auto& rock : game.rocks)
    {
        UpdateItemPhysics(rock, game.boulders, game.rocks, game.sticks, game.plants, dt);
    }
    for (auto& stick : game.sticks)
    {
        UpdateItemPhysics(stick, game.boulders, game.rocks, game.sticks, game.plants, dt);
    }
    for (auto& plant : game.plants)
    {
        UpdateItemPhysics(plant, game.boulders, game.rocks, game.sticks, game.plants, dt);
    }
}

static void DrawPlayerModel(const Player& player)
{
    Vector3 bodyPos = { player.position.x, player.position.y, player.position.z };
    DrawCube(bodyPos, PLAYER_MODEL_WIDTH, PLAYER_MODEL_HEIGHT, PLAYER_MODEL_DEPTH, Color{ 70, 120, 220, 255 });
    DrawCubeWires(bodyPos, PLAYER_MODEL_WIDTH, PLAYER_MODEL_HEIGHT, PLAYER_MODEL_DEPTH, BLUE);
}

static void DrawRock(const Item& item)
{
    DrawCube(item.position, ROCK_SIZE, ROCK_SIZE, ROCK_SIZE, ROCK_COLOR);
    DrawCubeWires(item.position, ROCK_SIZE, ROCK_SIZE, ROCK_SIZE, ROCK_OUTLINE_COLOR);
}

static void DrawSticks(const Item& item)
{
    DrawCube(item.position, STICK_WIDTH, STICK_HEIGHT, STICK_DEPTH, STICK_COLOR);
    DrawCubeWires(item.position, STICK_WIDTH, STICK_HEIGHT, STICK_DEPTH, STICK_OUTLINE_COLOR);
}

static void DrawPlant(const Item& item)
{
    Vector3 stemPos = { item.position.x, item.position.y - PLANT_SIZE / 4.0f, item.position.z };
    Vector3 leafPos = { item.position.x, item.position.y + PLANT_SIZE / 4.0f, item.position.z };
    DrawCube(stemPos, 0.15f, PLANT_SIZE / 2.0f, 0.15f, PLANT_STEM_COLOR);
    DrawCube(leafPos, 0.6f, 0.6f, 0.6f, PLANT_LEAF_COLOR);
    DrawCubeWires(leafPos, 0.6f, 0.6f, 0.6f, PLANT_LEAF_OUTLINE);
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
    DrawCube({ x, baseY + 1.6f, z }, 0.5f, 3.2f, 0.5f, Color{ 112, 76, 46, 255 });
    DrawCubeWires({ x, baseY + 1.6f, z }, 0.5f, 3.2f, 0.5f, Color{ 70, 46, 26, 255 });
    DrawCube({ x, baseY + 3.9f, z }, 2.4f, 1.7f, 2.4f, Color{ 42, 122, 56, 255 });
    DrawCubeWires({ x, baseY + 3.9f, z }, 2.4f, 1.7f, 2.4f, Color{ 24, 82, 38, 255 });
    DrawCube({ x, baseY + 4.9f, z }, 1.5f, 1.1f, 1.5f, Color{ 56, 148, 68, 255 });
}

static void DrawWorld(const Game& game)
{
    (void)0;
    for (const auto& box : game.boulders)
    {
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
        DrawCube({ p.x, p.y, p.z }, 0.5f, 0.9f, 0.4f, body);
        DrawCubeWires({ p.x, p.y, p.z }, 0.5f, 0.9f, 0.4f, RAYWHITE);
        DrawCube({ p.x, p.y + 0.68f, p.z }, 0.46f, 0.46f, 0.46f, Color{ 238, 205, 175, 255 });
        DrawCube({ p.x, p.y - 0.66f, p.z }, 0.42f, 0.55f, 0.36f, Color{ 50, 60, 92, 255 });
    }

    for (const auto& fire : game.campfires)
    {
        DrawCampfire(fire);
    }

    for (const auto& rock : game.rocks)
    {
        DrawRock(rock);
    }

    for (const auto& stick : game.sticks)
    {
        DrawSticks(stick);
    }

    for (const auto& plant : game.plants)
    {
        DrawPlant(plant);
    }

    DrawPlayerModel(game.player);
}

void DrawGameScene(const Game& game, int screenWidth, int screenHeight)
{
    Camera3D camera = { 0 };
    UpdateCamera(game.player.yaw, game.player.pitch, game.player.position, camera);

    BeginMode3D(camera);

    DrawWorld(game);

    DrawTerrainMesh();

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
            float w = 1.0f, h = 1.0f, d = 1.0f;
            if (previewType == ItemType::Rock) { w = h = d = ROCK_SIZE; ghost = plan.valid ? Color{ 190, 200, 210, 135 } : ghost; }
            else if (previewType == ItemType::Stick) { w = STICK_WIDTH; h = STICK_HEIGHT; d = STICK_DEPTH; }
            else if (previewType == ItemType::Plant) { w = h = d = PLANT_SIZE; ghost = plan.valid ? Color{ 90, 230, 130, 135 } : ghost; }
            else if (previewType == ItemType::Campfire) { w = 0.7f; h = 0.3f; d = 0.7f; ghost = plan.valid ? Color{ 255, 165, 70, 150 } : ghost; }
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
        // Show item name above crosshair
        const char* itemName = "";
        if (hit.type == ItemTypeKind::Rock) itemName = "Rock";
        else if (hit.type == ItemTypeKind::Stick) itemName = "Stick";
        else if (hit.type == ItemTypeKind::Plant) itemName = "Plant";
        else if (hit.type == ItemTypeKind::Boulder)
            itemName = (hit.index >= 0 && hit.index < (int)game.boulders.size() && game.boulders[hit.index].tree) ? "Tree" : "Boulder";

        int textWidth = MeasureText(itemName, 20);
        int nameX = screenWidth / 2 - textWidth / 2;
        int nameY = screenHeight / 2 - 60;
        // Dark shadow under white text so the name stays readable on any background.
        DrawText(itemName, nameX + 1, nameY + 1, 20, BLACK);
        DrawText(itemName, nameX, nameY, 20, RAYWHITE);
    }

    DrawInventoryUI(game.inventory, screenWidth, screenHeight);
    DrawSelectedItemPanel(game.inventory, screenWidth, screenHeight);
    DrawHeldItemText(game.inventory, screenWidth, screenHeight);
    DrawStaminaBar(game.player, screenWidth, screenHeight);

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

    // Write inventory
    file << "inventory\n";
    for (int i = 0; i < Inventory::SLOT_COUNT; i++)
    {
        const ItemStack& slot = game.inventory.slots[i];
        file << "  slot " << i << " " << (int)slot.type << " " << slot.count << "\n";
    }
    file << "selectedHotbar " << game.inventory.selectedHotbar << "\n";

    // Write rocks
    file << "rocks " << game.rocks.size() << "\n";
    for (const auto& rock : game.rocks)
    {
        file << "  rock " << rock.position.x << " " << rock.position.y << " " << rock.position.z << "\n";
    }

    // Write sticks
    file << "sticks " << game.sticks.size() << "\n";
    for (const auto& stick : game.sticks)
    {
        file << "  stick " << stick.position.x << " " << stick.position.y << " " << stick.position.z << "\n";
    }

    // Write plants
    file << "plants " << game.plants.size() << "\n";
    for (const auto& plant : game.plants)
    {
        file << "  plant " << plant.position.x << " " << plant.position.y << " " << plant.position.z << "\n";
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
        else if (type == "inventory")
        {
            // Inventory items follow
        }
        else if (type == "slot")
        {
            int index, typeInt, count;
            iss >> index >> typeInt >> count;
            if (index >= 0 && index < Inventory::SLOT_COUNT && typeInt >= (int)ItemType::Empty && typeInt <= (int)ItemType::Block && count >= 0)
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
                Item rock;
                rock.type = ItemType::Rock;
                rock.position = { x, y, z };
                rock.velocity = { 0, 0, 0 };
                rock.mass = 2.0f;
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
                Item stick;
                stick.type = ItemType::Stick;
                stick.position = { x, y, z };
                stick.velocity = { 0, 0, 0 };
                stick.mass = 0.5f;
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
                Item plant;
                plant.type = ItemType::Plant;
                plant.position = { x, y, z };
                plant.velocity = { 0, 0, 0 };
                plant.mass = 1.0f;
                plant.onGround = true;
                game.plants.push_back(plant);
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
