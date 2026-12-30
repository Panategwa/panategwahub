#include "inventory.h"
#include "../systems/game.h"
#include "../systems/inventory.h"
#include "ui.h"

extern Game* currentGame;

static Color GetItemIconColor(ItemType type)
{
    switch (type)
    {
        case ItemType::Rock: return Color{ 140, 140, 140, 255 };
        case ItemType::Stick: return Color{ 139, 69, 19, 255 };
        case ItemType::Plant: return Color{ 34, 139, 34, 255 };
        case ItemType::Campfire: return Color{ 255, 150, 40, 255 };
        case ItemType::Pickaxe: return Color{ 120, 135, 160, 255 };
        case ItemType::Block: return Color{ 175, 175, 182, 255 };
        case ItemType::Twig: return Color{ 170, 110, 60, 255 };
        case ItemType::Branch: return Color{ 125, 75, 35, 255 };
        case ItemType::Flint: return Color{ 72, 78, 92, 255 };
        case ItemType::MossRock: return Color{ 126, 140, 112, 255 };
        case ItemType::Fern: return Color{ 36, 122, 62, 255 };
        case ItemType::Flower: return Color{ 236, 120, 172, 255 };
        case ItemType::Herb: return Color{ 120, 190, 80, 255 };
        case ItemType::Bush: return Color{ 34, 104, 48, 255 };
        case ItemType::Apple: return Color{ 206, 44, 48, 255 };
        case ItemType::Berries: return Color{ 150, 40, 120, 255 };
        case ItemType::Bandage: return Color{ 236, 232, 220, 255 };
        case ItemType::Medkit: return Color{ 215, 65, 65, 255 };
        default: return Color{ 140, 140, 140, 255 };
    }
}

static const char* GetItemIconLetter(ItemType type)
{
    switch (type)
    {
        case ItemType::Rock: return "R";
        case ItemType::Stick: return "S";
        case ItemType::Plant: return "P";
        case ItemType::Campfire: return "C";
        case ItemType::Pickaxe: return "K";
        case ItemType::Block: return "B";
        case ItemType::Twig: return "T";
        case ItemType::Branch: return "Y";
        case ItemType::Flint: return "F";
        case ItemType::MossRock: return "M";
        case ItemType::Fern: return "N";
        case ItemType::Flower: return "O";
        case ItemType::Herb: return "H";
        case ItemType::Bush: return "U";
        case ItemType::Apple: return "A";
        case ItemType::Berries: return "E";
        case ItemType::Bandage: return "D";
        case ItemType::Medkit: return "+";
        default: return "";
    }
}

static void ClearSlot(ItemStack& slot)
{
    slot.type = ItemType::Empty;
    slot.count = 0;
}

static int GetSlotIndexAtMouse(const Vector2& mousePos, int screenWidth, int screenHeight, bool storageOpen)
{
    const int slotSize = 54;
    const int spacing = 8;
    int hotbarWidth = Inventory::HOTBAR_COUNT * slotSize + (Inventory::HOTBAR_COUNT - 1) * spacing;
    int hotbarX = screenWidth / 2 - hotbarWidth / 2;
    int hotbarY = screenHeight - slotSize - 24;
    
    // Hotbar slots (0-2)
    for (int i = 0; i < Inventory::HOTBAR_COUNT; i++)
    {
        Rectangle slotRect = {
            (float)(hotbarX + i * (slotSize + spacing)),
            (float)hotbarY,
            (float)slotSize,
            (float)slotSize
        };
        
        if (CheckCollisionPointRec(mousePos, slotRect))
        {
            return i;
        }
    }
    
    if (!storageOpen) return -1;
    
    // Storage slots (3-8)
    int storageX = hotbarX;
    int row1Y = hotbarY - slotSize - 20;
    int row2Y = row1Y - slotSize - 10;
    
    for (int i = 0; i < Inventory::HOTBAR_COUNT; i++)
    {
        Rectangle slotRect = {
            (float)(storageX + i * (slotSize + spacing)),
            (float)row2Y,
            (float)slotSize,
            (float)slotSize
        };
        
        if (CheckCollisionPointRec(mousePos, slotRect))
        {
            return 3 + i;
        }
    }
    
    for (int i = 0; i < Inventory::HOTBAR_COUNT; i++)
    {
        Rectangle slotRect = {
            (float)(storageX + i * (slotSize + spacing)),
            (float)row1Y,
            (float)slotSize,
            (float)slotSize
        };
        
        if (CheckCollisionPointRec(mousePos, slotRect))
        {
            return 6 + i;
        }
    }
    
    return -1;
}

void UpdateInventoryInput(Inventory& inventory, int screenWidth, int screenHeight)
{
    static int dragOriginSlot = -1;

    if (IsKeyPressed(KEY_ONE))
    {
        if (inventory.selectedSlot == 0)
        {
            inventory.selectedSlot = -1;
        }
        else
        {
            inventory.selectedHotbar = 0;
            inventory.selectedSlot = -1;
        }
    }
    if (IsKeyPressed(KEY_TWO))
    {
        if (inventory.selectedSlot == 1)
        {
            inventory.selectedSlot = -1;
        }
        else
        {
            inventory.selectedHotbar = 1;
            inventory.selectedSlot = -1;
        }
    }
    if (IsKeyPressed(KEY_THREE))
    {
        if (inventory.selectedSlot == 2)
        {
            inventory.selectedSlot = -1;
        }
        else
        {
            inventory.selectedHotbar = 2;
            inventory.selectedSlot = -1;
        }
    }

    if ((IsMouseButtonPressed(MOUSE_BUTTON_MIDDLE) || ActionPressed(GameAction::Inventory)) && !inventory.isHolding)
    {
        inventory.storageOpen = !inventory.storageOpen;
        AudioPlay(GameSound::Click);
    }

    // Controller: D-pad right/left cycles the hotbar slots.
    if (ActionPressed(GameAction::HotbarNext))
    {
        inventory.selectedHotbar = (inventory.selectedHotbar + 1) % Inventory::HOTBAR_COUNT;
        inventory.selectedSlot = -1;
    }
    if (ActionPressed(GameAction::HotbarPrev))
    {
        inventory.selectedHotbar = (inventory.selectedHotbar + Inventory::HOTBAR_COUNT - 1) % Inventory::HOTBAR_COUNT;
        inventory.selectedSlot = -1;
    }

    Vector2 mousePos = PointerPos();

    // Pick up item on click - also select the clicked slot
    if (PointerPressed() && !inventory.isHolding)
    {
        int slotIdx = GetSlotIndexAtMouse(mousePos, screenWidth, screenHeight, inventory.storageOpen);
        if (slotIdx >= 0 && inventory.slots[slotIdx].type != ItemType::Empty)
        {
            inventory.selectedSlot = slotIdx;
            inventory.heldItem = inventory.slots[slotIdx];
            ClearSlot(inventory.slots[slotIdx]);
            inventory.isHolding = true;
            dragOriginSlot = slotIdx;
        }
    }

    // Drop item on release
    if (PointerReleased() && inventory.isHolding)
    {
        int dropIdx = GetSlotIndexAtMouse(mousePos, screenWidth, screenHeight, inventory.storageOpen);

        if (dropIdx >= 0 && dropIdx < Inventory::SLOT_COUNT)
        {
            if (inventory.slots[dropIdx].type == ItemType::Empty)
            {
                inventory.slots[dropIdx] = inventory.heldItem;
            }
            else
            {
                // Preserve both items when moving onto an occupied slot.
                ItemStack destinationItem = inventory.slots[dropIdx];
                inventory.slots[dropIdx] = inventory.heldItem;
                inventory.slots[dragOriginSlot] = destinationItem;
            }
        }
        else
        {
            // Return item to original slot if dropped outside
            inventory.slots[dragOriginSlot] = inventory.heldItem;
        }

        ClearSlot(inventory.heldItem);
        inventory.isHolding = false;
        // Keep selectedSlot on the dropped position
        if (dropIdx >= 0 && dropIdx < Inventory::SLOT_COUNT)
        {
            inventory.selectedSlot = dropIdx;
        }
        else
        {
            inventory.selectedSlot = -1;
        }
        dragOriginSlot = -1;
    }

}

static void DrawItemIcon(float centerX, float centerY, const ItemStack& slot)
{
    const int slotSize = 54;
    
    Rectangle rect = {
        centerX - slotSize / 2,
        centerY - slotSize / 2,
        (float)slotSize,
        (float)slotSize
    };
    
    if (slot.type != ItemType::Empty)
    {
        Color itemColor = GetItemIconColor(slot.type);
        DrawRectangle(
            (int)rect.x + 8,
            (int)rect.y + 8,
            (int)rect.width - 16,
            (int)rect.height - 16,
            itemColor
        );

        const char* letter = GetItemIconLetter(slot.type);
        if (letter[0] != '\0')
        {
            DrawText(letter, (int)rect.x + 18, (int)rect.y + 12, 24, BLACK);
        }

        if (slot.count > 1)
        {
            const char* countText = TextFormat("%d", slot.count);
            DrawText(countText,
                (int)(rect.x + rect.width - 8 - MeasureText(countText, 14)),
                (int)(rect.y + rect.height - 20), 14, BLACK);
        }
    }
}

static void DrawTransSlot(Rectangle rect, const ItemStack& slot, bool selected)
{
    Color fill = Color{ 18, 24, 42, 190 };
    Color outline = selected ? Color{ 130, 180, 255, 255 } : Color{ 90, 108, 152, 255 };

    DrawRectangleRounded(rect, 0.22f, 8, fill);
    DrawRectangleRoundedLinesEx(rect, 0.22f, 8, selected ? 3.0f : 1.5f, outline);
}

static void DrawSlot(Rectangle rect, const ItemStack& slot, bool selected, bool hovered)
{
    bool hasHighlight = selected || hovered;
    Color fill = hasHighlight ? Color{ 44, 64, 106, 220 } : Color{ 18, 24, 42, 190 };
    Color outline = hasHighlight ? Color{ 130, 180, 255, 255 } : Color{ 90, 108, 152, 255 };

    DrawRectangleRounded(rect, 0.22f, 8, fill);
    DrawRectangleRoundedLinesEx(rect, 0.22f, 8, hasHighlight ? 3.0f : 1.5f, outline);

    if (slot.type != ItemType::Empty)
    {
        Color itemColor = GetItemIconColor(slot.type);
        DrawRectangle(
            (int)rect.x + 8,
            (int)rect.y + 8,
            (int)rect.width - 16,
            (int)rect.height - 16,
            itemColor
        );

        const char* letter = GetItemIconLetter(slot.type);
        if (letter[0] != '\0')
        {
            DrawText(letter, (int)rect.x + 18, (int)rect.y + 12, 24, BLACK);
        }

        if (slot.count > 1)
        {
            const char* countText = TextFormat("%d", slot.count);
            DrawText(countText,
                (int)(rect.x + rect.width - 8 - MeasureText(countText, 14)),
                (int)(rect.y + rect.height - 20), 14, BLACK);
        }
    }
}

void DrawInventoryUI(const Inventory& inventory, int screenWidth, int screenHeight)
{
    const int slotSize = 54;
    const int spacing = 8;
    const int hotbarCount = 3;

    int hotbarWidth = hotbarCount * slotSize + (hotbarCount - 1) * spacing;
    int hotbarX = screenWidth / 2 - hotbarWidth / 2;
    int hotbarY = screenHeight - slotSize - 24;

    Vector2 mousePos = PointerPos();
    int hoveredSlot = -1;
     
    // Determine hovered slot (for storage highlight)
    if (inventory.storageOpen)
    {
        int storageX = hotbarX;
        int row1Y = hotbarY - slotSize - 20;
        int row2Y = row1Y - slotSize - 10;
        
        for (int i = 0; i < hotbarCount; i++)
        {
            Rectangle slotRect = {
                (float)(storageX + i * (slotSize + spacing)),
                (float)row2Y,
                (float)slotSize,
                (float)slotSize
            };
            
            if (CheckCollisionPointRec(mousePos, slotRect))
            {
                hoveredSlot = 3 + i;
            }
        }
        
        for (int i = 0; i < hotbarCount; i++)
        {
            Rectangle slotRect = {
                (float)(storageX + i * (slotSize + spacing)),
                (float)row1Y,
                (float)slotSize,
                (float)slotSize
            };
            
            if (CheckCollisionPointRec(mousePos, slotRect))
            {
                hoveredSlot = 6 + i;
            }
        }
    }

    // Draw hotbar slots - highlight selectedSlot if set, otherwise selectedHotbar
    for (int i = 0; i < hotbarCount; i++)
    {
        Rectangle slotRect = {
            (float)(hotbarX + i * (slotSize + spacing)),
            (float)hotbarY,
            (float)slotSize,
            (float)slotSize
        };

        bool isSelected = (inventory.selectedSlot >= 0) ? (i == inventory.selectedSlot) : (i == inventory.selectedHotbar);
        DrawTransSlot(slotRect, inventory.slots[i], isSelected);
    }

    // Draw hotbar item icons on top of slot backgrounds
    for (int i = 0; i < hotbarCount; i++)
    {
        Rectangle slotRect = {
            (float)(hotbarX + i * (slotSize + spacing)),
            (float)hotbarY,
            (float)slotSize,
            (float)slotSize
        };

        DrawItemIcon(slotRect.x + slotSize/2, slotRect.y + slotSize/2, inventory.slots[i]);
    }

    if (inventory.storageOpen)
    {
        int storageX = hotbarX;
        int row1Y = hotbarY - slotSize - 20;
        int row2Y = row1Y - slotSize - 10;

        DrawText("Storage", screenWidth / 2 - MeasureText("Storage", 24) / 2, row2Y - 36, 24, Color{ 235, 240, 252, 255 });

        // Storage row 2 (slots 3-5) - highlight selectedSlot if it's in this row
        for (int i = 0; i < hotbarCount; i++)
        {
            Rectangle slotRect = {
                (float)(storageX + i * (slotSize + spacing)),
                (float)row2Y,
                (float)slotSize,
                (float)slotSize
            };

            bool isHovered = (3 + i == hoveredSlot);
            bool isSelected = (3 + i == inventory.selectedSlot);
            DrawSlot(slotRect, inventory.slots[3 + i], isSelected, isHovered);
        }

        // Storage row 1 (slots 6-8) - highlight selectedSlot if it's in this row
        for (int i = 0; i < hotbarCount; i++)
        {
            Rectangle slotRect = {
                (float)(storageX + i * (slotSize + spacing)),
                (float)row1Y,
                (float)slotSize,
                (float)slotSize
            };

            bool isHovered = (6 + i == hoveredSlot);
            bool isSelected = (6 + i == inventory.selectedSlot);
            DrawSlot(slotRect, inventory.slots[6 + i], isSelected, isHovered);
        }
    }

    // Draw the held item last, at the mouse position, so it is always on top
    // of every slot and panel.
    if (inventory.isHolding && inventory.heldItem.type != ItemType::Empty)
    {
        DrawItemIcon(mousePos.x, mousePos.y, inventory.heldItem);
    }
}
