#include "movement.h"
#include "collision.h"
#include "terrain.h"
#include "raymath.h"
#include "input.h"
#include "settings.h"
#include "audio.h"

#include <algorithm>
#include <cmath>

static const float ROCK_SIZE = 0.9f;
static const float STICK_WIDTH = 0.8f;
static const float STICK_DEPTH = 0.35f;
static const float STICK_HEIGHT = 0.35f;

static const float PLANT_SIZE = 1.0f;
static const float MOUSE_SENSITIVITY = 0.002f;

// --- Movement feel (all speeds in units per second) ---
static const float WALK_SPEED = 3.2f;      // target speed while walking
static const float SPRINT_SPEED = 6.0f;    // target speed while sprinting
static const float SWIM_SPEED = 1.8f;      // target speed in water
static const float JUMP_SPEED = 7.0f;      // upward speed of a jump
static const float GRAVITY = 15.0f;        // downward acceleration
// Acceleration: the horizontal velocity eases toward the target speed at this
// rate (per second). Bigger = quicker. The easing is frame-rate independent.
static const float GROUND_ACCEL = 13.0f;   // speeding up on the ground
static const float GROUND_STOP = 16.0f;    // slowing down on the ground
static const float AIR_ACCEL = 3.0f;       // steering while in the air
static const float WATER_ACCEL = 4.0f;     // speeding up in water
static const float STEP_SNAP = 0.4f;       // max drop snapped when walking downhill

static const float STAMINA_DEPLETION_RATE = 25.0f;
static const float STAMINA_REGEN_RATE = 12.5f;
static const float SPRINT_END_DELAY = 0.5f;
// The terrain is a Terrain::Size square. Keep the player inside it so you
// cannot walk off the edge of the world.
static const float TERRAIN_LIMIT = Terrain::Limit;
static const float MAX_STEP_TIME = 0.05f;  // clamp huge frame times (window drag, lag)

// Moves a value toward its target with smooth exponential easing.
static float EaseToward(float current, float target, float rate, float dt)
{
    float t = 1.0f - std::exp(-rate * dt);
    return current + (target - current) * t;
}

static bool CollidesWithAnySide(const Vector3& position, const std::vector<BoxCollider>& boxes)
{
    for (const auto& box : boxes)
    {
        if (PlayerSideTouchesBox(position, PLAYER_HALF_SIZE, box))
        {
            return true;
        }
    }

    return false;
}

static bool CollidesWithRocks(const Vector3& position, const std::vector<Item>& rocks, float playerFeetY)
{
    Vector3 rockHalf = { ROCK_SIZE / 2.0f, ROCK_SIZE / 2.0f, ROCK_SIZE / 2.0f };
    for (const auto& rock : rocks)
    {
        float rockTop = rock.position.y + rockHalf.y;

        // Allow horizontal movement if player is standing ON TOP of the rock
        // (feet are close to the rock's top surface)
        if (playerFeetY >= rockTop - 0.1f && playerFeetY <= rockTop + 0.8f)
        {
            continue; // Player is standing on top, allow movement
        }

        // Allow jumping over if player is above the rock
        if (playerFeetY > rockTop + 0.2f)
        {
            continue; // Player is above the rock, can pass over it
        }

        if (PlayerIntersectsItem(position, PLAYER_HALF_SIZE, rock.position, rockHalf))
        {
            return true;
        }
    }

    return false;
}

static bool CollidesWithSticks(const Vector3& position, const std::vector<Item>& sticks, float playerFeetY)
{
    Vector3 stickHalf = { STICK_WIDTH / 2.0f, STICK_HEIGHT / 2.0f, STICK_DEPTH / 2.0f };
    for (const auto& stick : sticks)
    {
        float stickTop = stick.position.y + stickHalf.y;

        // Allow horizontal movement if player is standing ON TOP of the stick
        if (playerFeetY >= stickTop - 0.1f && playerFeetY <= stickTop + 0.8f)
        {
            continue; // Player is standing on top, allow movement
        }

        // Allow jumping over if player is above the stick
        if (playerFeetY > stickTop + 0.2f)
        {
            continue; // Player is above the stick, can pass over it
        }

        if (PlayerIntersectsItem(position, PLAYER_HALF_SIZE, stick.position, stickHalf))
        {
            return true;
        }
    }

    return false;
}

static bool CollidesWithPlants(const Vector3& position, const std::vector<Item>& plants, float playerFeetY)
{
    Vector3 plantHalf = { PLANT_SIZE / 2.0f, PLANT_SIZE / 2.0f, PLANT_SIZE / 2.0f };
    for (const auto& plant : plants)
    {
        float plantTop = plant.position.y + plantHalf.y;

        // Allow horizontal movement if player is standing ON TOP of the plant
        if (playerFeetY >= plantTop - 0.1f && playerFeetY <= plantTop + 0.8f)
            continue;

        // Allow jumping over if player is above the plant
        if (playerFeetY > plantTop + 0.2f)
            continue;

        if (PlayerIntersectsItem(position, PLAYER_HALF_SIZE, plant.position, plantHalf))
            return true;
    }

    return false;
}

static void TryMoveX(Player& player, float deltaX, const std::vector<BoxCollider>& boxes, const std::vector<Item>& rocks, const std::vector<Item>& sticks, const std::vector<Item>& plants)
{
    if (deltaX == 0.0f) return;

    float oldX = player.position.x;
    player.position.x += deltaX;

    if (player.position.x > TERRAIN_LIMIT || player.position.x < -TERRAIN_LIMIT)
    {
        player.position.x = oldX;
        player.velocity.x = 0.0f;
        return;
    }

    float playerFeetY = player.position.y - PLAYER_HALF_SIZE.y;
    if (CollidesWithAnySide(player.position, boxes) || CollidesWithRocks(player.position, rocks, playerFeetY) || CollidesWithSticks(player.position, sticks, playerFeetY) || CollidesWithPlants(player.position, plants, playerFeetY))
    {
        // Blocked by a wall: lose the horizontal speed in this direction.
        player.position.x = oldX;
        player.velocity.x = 0.0f;
    }
}

static void TryMoveZ(Player& player, float deltaZ, const std::vector<BoxCollider>& boxes, const std::vector<Item>& rocks, const std::vector<Item>& sticks, const std::vector<Item>& plants)
{
    if (deltaZ == 0.0f) return;

    float oldZ = player.position.z;
    player.position.z += deltaZ;

    if (player.position.z > TERRAIN_LIMIT || player.position.z < -TERRAIN_LIMIT)
    {
        player.position.z = oldZ;
        player.velocity.z = 0.0f;
        return;
    }

    float playerFeetY = player.position.y - PLAYER_HALF_SIZE.y;
    if (CollidesWithAnySide(player.position, boxes) || CollidesWithRocks(player.position, rocks, playerFeetY) || CollidesWithSticks(player.position, sticks, playerFeetY) || CollidesWithPlants(player.position, plants, playerFeetY))
    {
        player.position.z = oldZ;
        player.velocity.z = 0.0f;
    }
}

static void TryMoveY(Player& player, float deltaY, const std::vector<BoxCollider>& boxes, const std::vector<Item>& rocks, const std::vector<Item>& sticks, const std::vector<Item>& plants)
{
    if (deltaY == 0.0f) return;

    float oldY = player.position.y;
    player.position.y += deltaY;
    player.onGround = false;

    // Ground or water surface: the player floats on lakes.
    float floorY = Terrain::FloorHeight(player.position.x, player.position.z);
    if (player.position.y - PLAYER_HALF_SIZE.y <= floorY)
    {
        player.position.y = floorY + PLAYER_HALF_SIZE.y;
        player.velocity.y = 0.0f;
        player.onGround = true;
        return;
    }

    for (const auto& box : boxes)
    {
        if (!AABBIntersects(player.position, PLAYER_HALF_SIZE, box.center, box.halfSize))
        {
            continue;
        }

        float boxTop = box.center.y + box.halfSize.y;
        float boxBottom = box.center.y - box.halfSize.y;

        float playerBottomOld = oldY - PLAYER_HALF_SIZE.y;
        float playerTopOld = oldY + PLAYER_HALF_SIZE.y;
        float playerBottomNew = player.position.y - PLAYER_HALF_SIZE.y;
        float playerTopNew = player.position.y + PLAYER_HALF_SIZE.y;

        if (deltaY < 0.0f && playerBottomOld >= boxTop && playerBottomNew <= boxTop)
        {
            player.position.y = boxTop + PLAYER_HALF_SIZE.y;
            player.velocity.y = 0.0f;
            player.onGround = true;
            return;
        }

        if (deltaY > 0.0f && playerTopOld <= boxBottom && playerTopNew >= boxBottom)
        {
            player.position.y = boxBottom - PLAYER_HALF_SIZE.y;
            player.velocity.y = 0.0f;
            return;
        }

        player.position.y = oldY;
        player.velocity.y = 0.0f;
        return;
    }

    // Check item collisions for vertical movement
    float playerFeetY = player.position.y - PLAYER_HALF_SIZE.y;
    float playerFeetOld = oldY - PLAYER_HALF_SIZE.y;

    // Check landing on rocks
    for (const auto& rock : rocks)
    {
        Vector3 rockHalf = { ROCK_SIZE / 2.0f, ROCK_SIZE / 2.0f, ROCK_SIZE / 2.0f };
        float rockTop = rock.position.y + rockHalf.y;

        // Check if player is falling onto the rock
        if (deltaY < 0.0f && playerFeetOld >= rockTop && playerFeetY <= rockTop)
        {
            // Check horizontal overlap
            if (std::fabs(player.position.x - rock.position.x) < (PLAYER_HALF_SIZE.x + rockHalf.x) &&
                std::fabs(player.position.z - rock.position.z) < (PLAYER_HALF_SIZE.z + rockHalf.z))
            {
                player.position.y = rockTop + PLAYER_HALF_SIZE.y;
                player.velocity.y = 0.0f;
                player.onGround = true;
                return;
            }
        }
    }

    // Check landing on sticks
    for (const auto& stick : sticks)
    {
        Vector3 stickHalf = { STICK_WIDTH / 2.0f, STICK_HEIGHT / 2.0f, STICK_DEPTH / 2.0f };
        float stickTop = stick.position.y + stickHalf.y;

        // Check if player is falling onto the stick
        if (deltaY < 0.0f && playerFeetOld >= stickTop && playerFeetY <= stickTop)
        {
            // Check horizontal overlap
            if (std::fabs(player.position.x - stick.position.x) < (PLAYER_HALF_SIZE.x + stickHalf.x) &&
                std::fabs(player.position.z - stick.position.z) < (PLAYER_HALF_SIZE.z + stickHalf.z))
            {
                player.position.y = stickTop + PLAYER_HALF_SIZE.y;
                player.velocity.y = 0.0f;
                player.onGround = true;
                return;
            }
        }
    }

    // Check landing on plants
    for (const auto& plant : plants)
    {
        Vector3 plantHalf = { PLANT_SIZE / 2.0f, PLANT_SIZE / 2.0f, PLANT_SIZE / 2.0f };
        float plantTop = plant.position.y + plantHalf.y;

        if (deltaY < 0.0f && playerFeetOld >= plantTop && playerFeetY <= plantTop)
        {
            if (std::fabs(player.position.x - plant.position.x) < (PLAYER_HALF_SIZE.x + plantHalf.x) &&
                std::fabs(player.position.z - plant.position.z) < (PLAYER_HALF_SIZE.z + plantHalf.z))
            {
                player.position.y = plantTop + PLAYER_HALF_SIZE.y;
                player.velocity.y = 0.0f;
                player.onGround = true;
                return;
            }
        }
    }

    // Check side collision with items (block movement into items)
    if (CollidesWithRocks(player.position, rocks, playerFeetY) || CollidesWithSticks(player.position, sticks, playerFeetY) || CollidesWithPlants(player.position, plants, playerFeetY))
    {
        player.position.y = oldY;
        player.velocity.y = 0.0f;
        return;
    }
}

void UpdatePlayerMovement(Player& player, const std::vector<BoxCollider>& boxes, std::vector<Item>& rocks, std::vector<Item>& sticks, const std::vector<Item>& plants, bool lockCamera)
{
    // Clamp the step so a long frame (window drag, lag) cannot push the player
    // through walls or launch them.
    float dt = GetFrameTime();
    if (dt <= 0.0f) dt = 1.0f / 60.0f;
    if (dt > MAX_STEP_TIME) dt = MAX_STEP_TIME;

    Vector2 mouseDelta = GetMouseDelta();
    float sensitivity = MOUSE_SENSITIVITY * GetSettings().mouseSensitivity;

    // Camera lock - skip look when inventory is active
    if (!lockCamera)
    {
        // Fixed: left/right no longer inverted
        player.yaw -= mouseDelta.x * sensitivity;
        player.pitch -= mouseDelta.y * sensitivity;

        // Controller: right stick turns the camera.
        float lookX = 0.0f, lookY = 0.0f;
        if (PadLook(lookX, lookY))
        {
            const float PAD_LOOK_SPEED = 2.6f; // radians per second at full stick
            float padSensitivity = PAD_LOOK_SPEED * GetSettings().mouseSensitivity;
            player.yaw -= lookX * padSensitivity * dt;
            player.pitch -= lookY * padSensitivity * dt;
        }
        player.pitch = std::clamp(player.pitch, -PI/2.0f + 0.001f, PI/2.0f - 0.001f);
    }

    Vector3 forward = {
        std::sin(player.yaw),
        0.0f,
        std::cos(player.yaw)
    };
    Vector3 right = { -forward.z, 0.0f, forward.x };

    Vector3 wish = { 0.0f, 0.0f, 0.0f };

    if (ActionDown(GameAction::MoveForward)) wish = Vector3Add(wish, forward);
    if (ActionDown(GameAction::MoveBack)) wish = Vector3Subtract(wish, forward);
    if (ActionDown(GameAction::MoveRight)) wish = Vector3Add(wish, right);
    if (ActionDown(GameAction::MoveLeft)) wish = Vector3Subtract(wish, right);

    // Controller: left stick moves the player (stick up = forward).
    float padMoveX = PadMoveX();
    float padMoveY = PadMoveY();
    if (padMoveX != 0.0f || padMoveY != 0.0f)
    {
        wish.x += forward.x * (-padMoveY) + right.x * padMoveX;
        wish.z += forward.z * (-padMoveY) + right.z * padMoveX;
    }

    wish.y = 0.0f;
    bool isMoving = false;
    float wishLength = Vector3Length(wish);
    if (wishLength > 0.001f)
    {
        // Full tilt and keyboard diagonals are limited to speed 1; a lightly
        // tilted stick walks slower.
        if (wishLength > 1.0f) wish = Vector3Normalize(wish);
        isMoving = true;
    }

    // Floating in a lake: feet under the water surface.
    float feetY = player.position.y - PLAYER_HALF_SIZE.y;
    bool inWater = Terrain::IsWater(player.position.x, player.position.z) &&
        feetY <= Terrain::WaterLevel + 0.05f;

    // Check if sprinting (Shift + moving, not in water)
    bool isSprinting = isMoving && ActionDown(GameAction::Sprint) && player.stamina > 0.0f && !inWater;

    // Track sprint end time for delay
    if (isSprinting)
    {
        player.timeSinceSprintEnded = 0.0f;
    }
    else if (player.timeSinceSprintEnded < SPRINT_END_DELAY)
    {
        player.timeSinceSprintEnded += dt;
    }

    // Check if regen delay is over
    bool canRegen = player.timeSinceSprintEnded >= SPRINT_END_DELAY;

    // Stamina system (no fading)
    if (isSprinting && player.stamina > 0.0f)
    {
        player.stamina -= STAMINA_DEPLETION_RATE * dt;
        if (player.stamina < 0.0f) player.stamina = 0.0f;
    }
    else if (!isSprinting && canRegen && player.stamina < player.maxStamina)
    {
        player.stamina += STAMINA_REGEN_RATE * dt;
        if (player.stamina > player.maxStamina) player.stamina = player.maxStamina;
    }

    // Target speed based on sprinting, stamina and water
    float targetSpeed;
    if (isSprinting)
    {
        // The sprint fades toward walk speed as stamina runs out.
        float staminaRatio = player.stamina / player.maxStamina;
        float speedMultiplier = 0.5f + (0.5f * staminaRatio);
        targetSpeed = SPRINT_SPEED * speedMultiplier;
    }
    else if (inWater)
    {
        targetSpeed = SWIM_SPEED;
    }
    else
    {
        targetSpeed = WALK_SPEED;
    }

    // Ease the horizontal velocity toward the wanted velocity (acceleration).
    Vector3 targetVelocity = { wish.x * targetSpeed, 0.0f, wish.z * targetSpeed };
    float accelRate;
    if (inWater) accelRate = WATER_ACCEL;
    else if (player.onGround) accelRate = isMoving ? GROUND_ACCEL : GROUND_STOP;
    else accelRate = AIR_ACCEL;

    player.velocity.x = EaseToward(player.velocity.x, targetVelocity.x, accelRate, dt);
    player.velocity.z = EaseToward(player.velocity.z, targetVelocity.z, accelRate, dt);
    if (std::fabs(player.velocity.x) < 0.01f && !isMoving) player.velocity.x = 0.0f;
    if (std::fabs(player.velocity.z) < 0.01f && !isMoving) player.velocity.z = 0.0f;

    bool wasOnGround = player.onGround;
    TryMoveX(player, player.velocity.x * dt, boxes, rocks, sticks, plants);
    TryMoveZ(player, player.velocity.z * dt, boxes, rocks, sticks, plants);

    bool jumped = false;
    if (ActionPressed(GameAction::Jump) && player.onGround)
    {
        player.velocity.y = JUMP_SPEED;
        player.onGround = false;
        jumped = true;
        AudioPlay(GameSound::Jump);
    }

    // Walking down a slope: stick to the ground instead of briefly falling.
    if (wasOnGround && !jumped && player.velocity.y <= 0.0f)
    {
        float floorY = Terrain::FloorHeight(player.position.x, player.position.z);
        float feet = player.position.y - PLAYER_HALF_SIZE.y;
        if (feet > floorY && feet - floorY <= STEP_SNAP)
        {
            player.position.y = floorY + PLAYER_HALF_SIZE.y;
            player.velocity.y = 0.0f;
            player.onGround = true;
        }
    }

    player.velocity.y -= GRAVITY * dt;
    float fallSpeed = player.velocity.y;
    bool groundedBefore = player.onGround;
    TryMoveY(player, player.velocity.y * dt, boxes, rocks, sticks, plants);

    // Sounds: a thump on landing, and soft steps while walking on the ground.
    if (player.onGround && !groundedBefore && fallSpeed < -4.0f && !inWater)
        AudioPlay(GameSound::Land);

    static float stepDistance = 0.0f;
    if (player.onGround && isMoving && !inWater)
    {
        stepDistance += std::sqrt(player.velocity.x * player.velocity.x + player.velocity.z * player.velocity.z) * dt;
        if (stepDistance >= (isSprinting ? 2.6f : 2.1f))
        {
            stepDistance = 0.0f;
            AudioPlay(GameSound::Step);
        }
    }
}
