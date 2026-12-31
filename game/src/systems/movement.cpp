#include "movement.h"
#include "collision.h"
#include "terrain.h"
#include "raymath.h"
#include "input.h"
#include "settings.h"
#include "audio.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

static const float ROCK_SIZE = 0.9f;
static const float STICK_WIDTH = 0.8f;
static const float STICK_DEPTH = 0.35f;
static const float STICK_HEIGHT = 0.35f;

static const float PLANT_SIZE = 1.0f;
static const float MOUSE_SENSITIVITY = 0.002f;

// --- Movement feel (all speeds in units per second) ---
static const float WALK_SPEED = 3.2f;      // target speed while walking
static const float SPRINT_SPEED = 6.0f;    // target speed while sprinting
static const float CROUCH_SPEED = 1.6f;    // target speed while crouching
static const float SWIM_SPEED = 1.8f;      // target speed in water
static const float GRAVITY = 15.0f;        // downward acceleration
// Acceleration: the horizontal velocity eases toward the target speed at this
// rate (per second). Bigger = quicker. The easing is frame-rate independent.
static const float GROUND_ACCEL = 13.0f;   // speeding up on the ground
static const float GROUND_STOP = 16.0f;    // slowing down on the ground
static const float AIR_ACCEL = 3.0f;       // steering while in the air
static const float WATER_ACCEL = 4.0f;     // speeding up in water
static const float STEP_SNAP = 0.4f;       // max drop snapped when walking downhill
static const float STAND_TOLERANCE = 0.06f; // feet this close below a box top still count as on it

// --- Body height ---
static const float STAND_HALF_HEIGHT = 0.90f;  // PLAYER_HALF_SIZE.y
static const float CROUCH_HALF_HEIGHT = 0.55f; // head drops when crouching
static const float SLIDE_HALF_HEIGHT = 0.40f;  // lower than crouching
static const float HEIGHT_RATE = 16.0f;        // how fast the body lowers/raises

// --- Stamina ---
static const float SPRINT_STAMINA_RATE = 2.0f;   // per second of sprinting
static const float SLIDE_STAMINA_RATE = 5.0f;    // per second of sliding
static const float JUMP_STAMINA_RATE = 5.0f;     // 1 stamina per 0.2 s of charging (a full jump)
static const float STAMINA_REGEN_RATE = 12.5f;   // per second when resting
static const float SPRINT_END_DELAY = 0.5f;      // wait before stamina comes back

// --- Sliding ---
static const float SLIDE_MIN_SPEED = 4.2f;    // must be moving this fast to slide
static const float SLIDE_START_SPEED = 6.9f;  // a little faster than sprinting
static const float SLIDE_END_SPEED = 3.0f;    // slide stops below this speed
static const float SLIDE_DECEL = 2.2f;        // speed lost per second
static const float SLIDE_COOLDOWN = 5.0f;     // wait after a slide ends

// --- Charged jump ---
static const float JUMP_HOLD_MAX = 0.2f;      // longest charge in seconds
static const float JUMP_SPEED_MIN = 5.4f;     // short tap
static const float JUMP_SPEED_MAX = 6.5f;     // full charge (0.2 s hold)
static const float JUMP_CHARGE_DROP = 0.12f;  // body lowers up to this while charging
static const float JUMP_CHARGE_SLOW = 0.65f;  // move speed factor while charging

// --- Fall damage ---
static const float FALL_SAFE_SPEED = 9.0f;      // hitting the ground slower is safe
static const float FALL_DAMAGE_PER_SPEED = 4.0f; // health lost per unit of extra speed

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

static Vector3 PlayerHalf(const Player& player)
{
    return { PLAYER_HALF_SIZE.x, player.halfHeight, PLAYER_HALF_SIZE.z };
}

static bool CollidesWithAnySide(const Player& player, const std::vector<BoxCollider>& boxes)
{
    Vector3 half = PlayerHalf(player);
    for (const auto& box : boxes)
    {
        if (PlayerSideTouchesBox(player.position, half, box))
        {
            return true;
        }
    }

    return false;
}

// Top of the highest box (boulder, stone block) whose top is at or below the
// feet, at the player's current XZ position. Returns -1000 when the player is
// not over any box. This lets a box top work as solid ground just like the
// terrain, so standing on a boulder does not feel slippery.
static float BoxTopUnderFeet(const Player& player, const std::vector<BoxCollider>& boxes, float feetLimit)
{
    float best = -1000.0f;
    for (const auto& box : boxes)
    {
        if (std::fabs(player.position.x - box.center.x) >= PLAYER_HALF_SIZE.x + box.halfSize.x)
            continue;
        if (std::fabs(player.position.z - box.center.z) >= PLAYER_HALF_SIZE.z + box.halfSize.z)
            continue;
        float top = box.center.y + box.halfSize.y;
        if (top <= feetLimit + STAND_TOLERANCE && top > best)
            best = top;
    }
    return best;
}

// Solid ground items block the player. Small things such as twigs, flowers,
// herbs and fruit can be walked through (see IsSolidWorldItem).
static bool CollidesWithSolidItem(const Player& player, const Vector3& itemPos, ItemType type)
{
    if (!IsSolidWorldItem(type))
        return false;
    Vector3 half = GetItemHalfExtents(type);
    float itemTop = itemPos.y + half.y;
    float playerFeetY = player.position.y - player.halfHeight;

    // Allow horizontal movement if the player stands on top of the item or is
    // above it (jumping over).
    if (playerFeetY >= itemTop - 0.1f)
        return false;

    return PlayerIntersectsItem(player.position, PlayerHalf(player), itemPos, half);
}

static bool CollidesWithItems(const Player& player, const std::vector<Item>& rocks, const std::vector<Item>& sticks, const std::vector<Item>& plants)
{
    for (const auto& item : rocks)
        if (CollidesWithSolidItem(player, item.position, item.type)) return true;
    for (const auto& item : sticks)
        if (CollidesWithSolidItem(player, item.position, item.type)) return true;
    for (const auto& item : plants)
        if (CollidesWithSolidItem(player, item.position, item.type)) return true;
    return false;
}

// Pushes the player out of solid items after movement. If the feet are close to
// the top of the item, the player steps up on top of it. Otherwise the player
// is pushed out sideways. This keeps the player from getting stuck inside an
// item when spawning on one or landing on its edge.
static void ResolveItemOverlap(Player& player, const std::vector<Item>& rocks, const std::vector<Item>& sticks, const std::vector<Item>& plants)
{
    auto Fix = [&](const std::vector<Item>& items) {
        for (const auto& item : items)
        {
            if (!IsSolidWorldItem(item.type))
                continue;
            Vector3 half = GetItemHalfExtents(item.type);
            Vector3 playerHalf = PlayerHalf(player);
            if (!AABBIntersects(player.position, playerHalf, item.position, half))
                continue;

            float top = item.position.y + half.y;
            float feet = player.position.y - player.halfHeight;
            if (feet >= top - 0.55f && player.velocity.y <= 0.01f)
            {
                // Step up onto the item.
                player.position.y = top + player.halfHeight;
                player.velocity.y = 0.0f;
                player.onGround = true;
                continue;
            }

            // Push out on the axis with the smallest overlap.
            float dx = player.position.x - item.position.x;
            float dz = player.position.z - item.position.z;
            float overlapX = (playerHalf.x + half.x) - std::fabs(dx);
            float overlapZ = (playerHalf.z + half.z) - std::fabs(dz);
            if (overlapX < overlapZ)
            {
                float dir = (dx >= 0.0f) ? 1.0f : -1.0f;
                player.position.x += dir * (overlapX + 0.001f);
                player.velocity.x = 0.0f;
            }
            else
            {
                float dir = (dz >= 0.0f) ? 1.0f : -1.0f;
                player.position.z += dir * (overlapZ + 0.001f);
                player.velocity.z = 0.0f;
            }
        }
    };
    Fix(rocks);
    Fix(sticks);
    Fix(plants);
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

    if (CollidesWithAnySide(player, boxes) || CollidesWithItems(player, rocks, sticks, plants))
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

    if (CollidesWithAnySide(player, boxes) || CollidesWithItems(player, rocks, sticks, plants))
    {
        player.position.z = oldZ;
        player.velocity.z = 0.0f;
    }
}

static void TryMoveY(Player& player, float deltaY, const std::vector<BoxCollider>& boxes, const std::vector<Item>& rocks, const std::vector<Item>& sticks, const std::vector<Item>& plants)
{
    if (deltaY == 0.0f) return;

    float halfH = player.halfHeight;
    Vector3 half = PlayerHalf(player);

    float oldY = player.position.y;
    player.position.y += deltaY;
    player.onGround = false;

    float oldFeet = oldY - halfH;
    float newFeet = player.position.y - halfH;

    // Floor: the ground, the water surface, or the top of a boulder or stone
    // block that the feet are on. The small tolerance keeps a player who
    // stands on a box top (rounding can put the feet a hair below it) from
    // falling through and losing the ground state.
    float floorY = Terrain::FloorHeight(player.position.x, player.position.z);
    float boxTop = BoxTopUnderFeet(player, boxes, oldFeet);
    if (boxTop > floorY) floorY = boxTop;
    if (newFeet <= floorY)
    {
        player.position.y = floorY + halfH;
        player.velocity.y = 0.0f;
        player.onGround = true;
        return;
    }

    // Ceiling: rising into the bottom of a box.
    if (deltaY > 0.0f)
    {
        for (const auto& box : boxes)
        {
            if (!AABBIntersects(player.position, half, box.center, box.halfSize))
                continue;
            float boxBottom = box.center.y - box.halfSize.y;
            if (oldY + halfH <= boxBottom + 0.001f)
            {
                player.position.y = boxBottom - halfH;
                player.velocity.y = 0.0f;
                return;
            }
        }
    }

    // Blocked sideways by a box: undo the vertical step.
    if (CollidesWithAnySide(player, boxes))
    {
        player.position.y = oldY;
        player.velocity.y = 0.0f;
        return;
    }

    // Check item collisions for vertical movement
    float playerFeetY = player.position.y - halfH;
    float playerFeetOld = oldY - halfH;

    // Check landing on top of solid items (rocks, branches, bushes ...).
    // The small tolerance lets a player who sank a hair into the top land on it.
    auto TryLandOn = [&](const std::vector<Item>& items) -> bool
    {
        for (const auto& item : items)
        {
            if (!IsSolidWorldItem(item.type))
                continue;
            Vector3 itemHalf = GetItemHalfExtents(item.type);
            float top = item.position.y + itemHalf.y;
            if (deltaY < 0.0f && playerFeetOld >= top - 0.06f && playerFeetY <= top)
            {
                if (std::fabs(player.position.x - item.position.x) < (half.x + itemHalf.x) &&
                    std::fabs(player.position.z - item.position.z) < (half.z + itemHalf.z))
                {
                    player.position.y = top + halfH;
                    player.velocity.y = 0.0f;
                    player.onGround = true;
                    return true;
                }
            }
        }
        return false;
    };
    if (TryLandOn(rocks) || TryLandOn(sticks) || TryLandOn(plants))
        return;

    // Check side collision with items (block movement into items)
    if (CollidesWithItems(player, rocks, sticks, plants))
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
    float feetY = player.position.y - player.halfHeight;
    bool inWater = Terrain::IsWater(player.position.x, player.position.z) &&
        feetY <= Terrain::WaterLevel + 0.05f;

    float horizSpeed = std::sqrt(player.velocity.x * player.velocity.x + player.velocity.z * player.velocity.z);

    // Low health (under 50) makes everything slower and weaker, step by step.
    // 0 at 50 health or more, 1 near 0 health.
    float lowSeverity = LowHealthSeverity(player);
    float speedFactor = 1.0f - 0.42f * lowSeverity;   // walking, running, swimming
    float jumpPowerFactor = 1.0f - 0.30f * lowSeverity; // jump height
    float jumpChargeFactor = 1.0f - 0.50f * lowSeverity; // charge speed at low health

    // Cooldown counts down all the time, even in the air.
    if (player.slideCooldown > 0.0f)
    {
        player.slideCooldown -= dt;
        if (player.slideCooldown < 0.0f) player.slideCooldown = 0.0f;
    }

    bool crouchHeld = ActionDown(GameAction::Crouch);

    // Start a slide: crouch key pressed while moving fast on the ground.
    if (ActionPressed(GameAction::Crouch) && player.onGround && !inWater && !player.sliding &&
        player.slideCooldown <= 0.0f && player.stamina > 0.0f && horizSpeed >= SLIDE_MIN_SPEED)
    {
        player.sliding = true;
        player.slideDirX = player.velocity.x / horizSpeed;
        player.slideDirZ = player.velocity.z / horizSpeed;
        player.slideSpeed = std::max(horizSpeed, SLIDE_START_SPEED);
        player.jumpCharging = false;
        player.jumpHold = 0.0f;
        player.jumpCharge = 0.0f;
    }

    // A slide ends when the key is released, the speed drops, the player
    // leaves the ground or the stamina runs out. Then the cooldown starts.
    if (player.sliding)
    {
        player.slideSpeed -= SLIDE_DECEL * dt;
        bool keepSliding = crouchHeld && player.onGround && !inWater &&
            player.slideSpeed > SLIDE_END_SPEED && player.stamina > 0.0f;
        if (!keepSliding)
        {
            player.sliding = false;
            player.slideSpeed = 0.0f;
            player.slideCooldown = SLIDE_COOLDOWN;
        }
    }

    bool isCrouching = crouchHeld && !player.sliding;

    // Charged jump: hold Space on the ground. The longer the hold, the lower
    // the body gets and the stronger the jump when Space is released.
    bool jumpHeld = ActionDown(GameAction::Jump);
    bool jumped = false;
    if (jumpHeld && player.onGround && !inWater)
    {
        if (!player.jumpCharging)
        {
            player.jumpCharging = true;
            player.jumpHold = 0.0f;
            player.jumpCharge = 0.0f;
        }
        // Only hold time builds here. Stamina is not used while crouching down.
        // At low health the charge builds slower, so a full jump takes longer.
        player.jumpHold = std::min(JUMP_HOLD_MAX, player.jumpHold + dt * jumpChargeFactor);
        player.jumpCharge = player.jumpHold / JUMP_HOLD_MAX;
    }
    else if (player.jumpCharging)
    {
        // Space was let go (and the player is still on the ground): jump now.
        if (!jumpHeld && player.onGround && !inWater)
        {
            // Pay for the jump here, when it actually starts. A full charge
            // costs JUMP_HOLD_MAX * JUMP_STAMINA_RATE, a quick tap costs little.
            float cost = player.jumpCharge * JUMP_HOLD_MAX * JUMP_STAMINA_RATE;
            player.stamina = std::max(0.0f, player.stamina - cost);
            float power = (JUMP_SPEED_MIN + (JUMP_SPEED_MAX - JUMP_SPEED_MIN) * player.jumpCharge) * jumpPowerFactor;
            player.velocity.y = power;
            player.onGround = false;
            jumped = true;
            AudioPlay(GameSound::Jump);
        }
        player.jumpCharging = false;
        player.jumpHold = 0.0f;
        player.jumpCharge = 0.0f;
    }

    // Sprint: Ctrl + moving. No sprint while crouching, sliding, charging a
    // jump or in water.
    bool isSprinting = isMoving && ActionDown(GameAction::Sprint) && !crouchHeld && !player.sliding &&
        !player.jumpCharging && !inWater && player.stamina > 0.0f;

    // Track sprint end time for the regen delay.
    if (isSprinting || player.sliding)
        player.timeSinceSprintEnded = 0.0f;
    else if (player.timeSinceSprintEnded < SPRINT_END_DELAY)
        player.timeSinceSprintEnded += dt;
    bool canRegen = player.timeSinceSprintEnded >= SPRINT_END_DELAY;

    // Stamina costs. A jump paid for itself above, at the moment it started.
    if (isSprinting)
        player.stamina -= SPRINT_STAMINA_RATE * (1.0f + 0.35f * lowSeverity) * dt;
    if (player.sliding)
        player.stamina -= SLIDE_STAMINA_RATE * dt;
    if (player.stamina < 0.0f) player.stamina = 0.0f;

    if (!isSprinting && !player.sliding && !player.jumpCharging && canRegen && player.stamina < player.maxStamina)
    {
        player.stamina += STAMINA_REGEN_RATE * (1.0f - 0.65f * lowSeverity) * dt;
        if (player.stamina > player.maxStamina) player.stamina = player.maxStamina;
    }

    // --- Body height ---
    // Crouching, sliding and jump charging all lower the body. The center
    // moves with the height so the feet stay on the ground.
    float targetHalf = STAND_HALF_HEIGHT;
    if (player.sliding)
        targetHalf = SLIDE_HALF_HEIGHT;
    else if (isCrouching)
        targetHalf = CROUCH_HALF_HEIGHT;
    if (player.jumpCharging)
        targetHalf = std::min(targetHalf, STAND_HALF_HEIGHT - JUMP_CHARGE_DROP * player.jumpCharge);

    float oldHalf = player.halfHeight;
    player.halfHeight = EaseToward(oldHalf, targetHalf, HEIGHT_RATE, dt);
    if (std::fabs(player.halfHeight - oldHalf) > 0.00001f)
        player.position.y += player.halfHeight - oldHalf;

    // Target speed based on sliding, sprinting, crouching and water.
    float targetSpeed;
    if (player.sliding)
        targetSpeed = player.slideSpeed;
    else if (isSprinting)
        targetSpeed = SPRINT_SPEED;
    else if (inWater)
        targetSpeed = SWIM_SPEED;
    else if (isCrouching)
        targetSpeed = CROUCH_SPEED;
    else
        targetSpeed = WALK_SPEED;
    if (player.jumpCharging)
        targetSpeed *= JUMP_CHARGE_SLOW;
    targetSpeed *= speedFactor;

    if (player.sliding)
    {
        // A slide keeps its direction and eases down with slideSpeed.
        player.velocity.x = player.slideDirX * player.slideSpeed;
        player.velocity.z = player.slideDirZ * player.slideSpeed;
    }
    else
    {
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
    }

    bool wasOnGround = player.onGround;
    TryMoveX(player, player.velocity.x * dt, boxes, rocks, sticks, plants);
    TryMoveZ(player, player.velocity.z * dt, boxes, rocks, sticks, plants);

    // Walking down a slope: stick to the ground instead of briefly falling.
    if (wasOnGround && !jumped && player.velocity.y <= 0.0f)
    {
        float feet = player.position.y - player.halfHeight;
        float support = Terrain::FloorHeight(player.position.x, player.position.z);
        float top = BoxTopUnderFeet(player, boxes, feet);
        if (top > support) support = top;
        if (feet > support && feet - support <= STEP_SNAP)
        {
            player.position.y = support + player.halfHeight;
            player.velocity.y = 0.0f;
            player.onGround = true;
        }
    }

    player.velocity.y -= GRAVITY * dt;
    float fallSpeed = player.velocity.y;
    bool groundedBefore = player.onGround;
    TryMoveY(player, player.velocity.y * dt, boxes, rocks, sticks, plants);

    // Never leave the player stuck inside a solid item.
    ResolveItemOverlap(player, rocks, sticks, plants);

    // Landing: a thump, and fall damage from a fast or long fall.
    if (player.onGround && !groundedBefore && !jumped && !inWater)
    {
        float impact = -fallSpeed;
        if (impact > 4.0f)
            AudioPlay(GameSound::Land);
        if (impact > FALL_SAFE_SPEED)
        {
            float damage = (impact - FALL_SAFE_SPEED) * FALL_DAMAGE_PER_SPEED;
            player.health = std::max(0.0f, player.health - damage);
            AudioPlay(GameSound::Hurt);
            // A heavy fall can start bleeding. It hurts over time until a
            // bandage stops it or the body stops it by itself.
            if (damage >= 10.0f && player.health > 0.0f && !player.bleeding && (rand() % 100) < 50)
            {
                player.bleeding = true;
                player.bleedTimer = 25.0f + (float)(rand() % 16);
                player.bleedTick = 0.0f;
            }
        }
    }

    // Soft steps while walking on the ground.
    static float stepDistance = 0.0f;
    if (player.onGround && isMoving && !inWater)
    {
        stepDistance += horizSpeed * dt;
        if (stepDistance >= (isSprinting ? 2.6f : 2.1f))
        {
            stepDistance = 0.0f;
            AudioPlay(GameSound::Step);
        }
    }
}
