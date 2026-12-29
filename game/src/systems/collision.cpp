#include "collision.h"

#include <cmath>

bool AABBIntersects(const Vector3& aPos, const Vector3& aHalf, const Vector3& bPos, const Vector3& bHalf)
{
    return (std::fabs(aPos.x - bPos.x) <= (aHalf.x + bHalf.x)) &&
        (std::fabs(aPos.y - bPos.y) <= (aHalf.y + bHalf.y)) &&
        (std::fabs(aPos.z - bPos.z) <= (aHalf.z + bHalf.z));
}

bool PlayerIntersectsBox(const Vector3& playerPos, const Vector3& playerHalf, const BoxCollider& box)
{
    return AABBIntersects(playerPos, playerHalf, box.center, box.halfSize);
}

bool PlayerSideTouchesBox(const Vector3& playerPos, const Vector3& playerHalf, const BoxCollider& box)
{
    // Feet this close above the box top count as standing on it, not as a
    // side hit. The tolerance gives a stable "on top of the boulder" state.
    constexpr float epsilon = 0.06f;

    bool xOverlap = std::fabs(playerPos.x - box.center.x) < (playerHalf.x + box.halfSize.x);
    bool zOverlap = std::fabs(playerPos.z - box.center.z) < (playerHalf.z + box.halfSize.z);

    float feet = playerPos.y - playerHalf.y;
    float head = playerPos.y + playerHalf.y;
    float boxTop = box.center.y + box.halfSize.y;
    float boxBottom = box.center.y - box.halfSize.y;

    bool yOverlap = feet < boxTop - epsilon && head > boxBottom;

    return xOverlap && yOverlap && zOverlap;
}

bool PlayerIntersectsItem(const Vector3& playerPos, const Vector3& playerHalf, const Vector3& itemPos, const Vector3& itemHalf)
{
    return AABBIntersects(playerPos, playerHalf, itemPos, itemHalf);
}