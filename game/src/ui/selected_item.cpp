#include "selected_item.h"
#include "../systems/game.h"
#include "ui.h"

#include <cstdio>
#include <cstring>

void UpdateSelectedItemInput(Inventory& inventory)
{
    // Selected item panel is always open when inventory is open, no toggle needed
}

static const char* GetItemDescription(ItemType type)
{
    switch (type)
    {
        case ItemType::Rock:
            return "A sturdy stone. Handy for building and crafting.";
        case ItemType::Stick:
            return "A wooden stick. Light and easy to carry.";
        case ItemType::Plant:
            return "A leafy plant. Keep it for food or crafting.";
        case ItemType::Campfire:
            return "A warm fire. Aim at the ground and right-click to place it.";
        case ItemType::Pickaxe:
            return "Select it, look at a boulder and left-click to break it. Look at a tree to chop it.";
        case ItemType::Block:
            return "A stone block. Aim and right-click to place it. Stack blocks to climb.";
        case ItemType::Twig:
            return "A small twig. Counts as a stick for crafting.";
        case ItemType::Branch:
            return "A thick branch from a tree. Counts as a stick for crafting.";
        case ItemType::Flint:
            return "A dark sharp stone. Counts as a rock for crafting.";
        case ItemType::MossRock:
            return "A mossy rock. Counts as a rock for crafting.";
        case ItemType::Fern:
            return "A soft green fern. Counts as a plant for crafting.";
        case ItemType::Flower:
            return "A wildflower. Counts as a plant for crafting.";
        case ItemType::Herb:
            return "A healing herb. Select it and press F to eat. Restores health.";
        case ItemType::Bush:
            return "A berry bush. Counts as a plant for crafting.";
        case ItemType::Apple:
            return "A fresh apple. Select it and press F to eat. Restores hunger and a little thirst.";
        case ItemType::Berries:
            return "Sweet berries. Select them and press F to eat. Restores hunger.";
        case ItemType::Bandage:
            return "Select it and press F: restores 10 health and stops bleeding. Hold E near a hurt friend to bandage them.";
        case ItemType::Medkit:
            return "Hold E near a fallen friend within 10 seconds of their death to revive them with 10 health.";
        case ItemType::Empty:
        default:
            return "This slot is empty.";
    }
}

// Draws text wrapped to maxWidth and returns the next free Y position.
static int DrawWrappedText(const char* text, int x, int y, int fontSize, int maxWidth, Color color, int lineHeight)
{
    const char* words[64];
    int wordCount = 0;
    char buffer[256];
    strncpy(buffer, text ? text : "", sizeof(buffer) - 1);
    buffer[sizeof(buffer) - 1] = '\0';

    char* cursor = buffer;
    while (*cursor && wordCount < 64)
    {
        while (*cursor == ' ') cursor++;
        if (!*cursor) break;
        words[wordCount++] = cursor;
        while (*cursor && *cursor != ' ') cursor++;
        if (*cursor) *cursor++ = '\0';
    }

    char line[256] = "";
    for (int i = 0; i < wordCount; i++)
    {
        char candidate[256];
        if (line[0] == '\0') snprintf(candidate, sizeof(candidate), "%s", words[i]);
        else snprintf(candidate, sizeof(candidate), "%s %s", line, words[i]);

        if (MeasureText(candidate, fontSize) > maxWidth && line[0] != '\0')
        {
            DrawText(line, x, y, fontSize, color);
            y += lineHeight;
            snprintf(line, sizeof(line), "%s", words[i]);
        }
        else
        {
            snprintf(line, sizeof(line), "%s", candidate);
        }
    }

    if (line[0] != '\0')
    {
        DrawText(line, x, y, fontSize, color);
        y += lineHeight;
    }

    return y;
}

void DrawSelectedItemPanel(const Inventory& inventory, int screenWidth, int screenHeight)
{
    if (!inventory.storageOpen)
        return;

    const int slotSize = 54;
    const int spacing = 8;
    const int hotbarCount = 3;

    int hotbarWidth = hotbarCount * slotSize + (hotbarCount - 1) * spacing;
    int hotbarX = screenWidth / 2 - hotbarWidth / 2;
    int hotbarY = screenHeight - slotSize - 24;

    // Use selectedSlot if valid, otherwise use selectedHotbar
    int displaySlotIdx = inventory.selectedSlot >= 0 ? inventory.selectedSlot : inventory.selectedHotbar;
    if (displaySlotIdx < 0 || displaySlotIdx >= Inventory::SLOT_COUNT)
        displaySlotIdx = 0;
    ItemStack selectedSlot = inventory.slots[displaySlotIdx];
    ItemType selectedItemType = selectedSlot.type;
    const char* itemName = GetItemTypeName(selectedItemType);

    // Position to the right of the hotbar, larger panel, slightly higher than hotbar
    const float panelW = 250.0f;
    const float panelH = 150.0f;
    Rectangle panel = {
        (float)(hotbarX + hotbarWidth + 20),
        (float)(hotbarY - 110),
        panelW,
        panelH
    };

    DrawPanelBox(panel, Color{ 22, 28, 48, 238 }, Color{ 110, 136, 194, 255 }, 0.1f, 2.0f);

    DrawText("Selected item", (int)panel.x + 15, (int)panel.y + 10, 18, Color{ 170, 185, 215, 255 });

    char nameLine[64];
    if (selectedItemType != ItemType::Empty && selectedSlot.count > 1)
        snprintf(nameLine, sizeof(nameLine), "%s x%d", itemName, selectedSlot.count);
    else
        snprintf(nameLine, sizeof(nameLine), "%s", itemName);
    DrawText(nameLine, (int)panel.x + 15, (int)panel.y + 34, 22, RAYWHITE);

    DrawWrappedText(GetItemDescription(selectedItemType),
        (int)panel.x + 15, (int)panel.y + 68, 16, (int)panelW - 30, Color{ 196, 208, 232, 255 }, 20);
}

void DrawHeldItemText(const Inventory& inventory, int screenWidth, int screenHeight)
{
    const int slotSize = 54;
    const int spacing = 8;
    const int hotbarCount = 3;

    int hotbarWidth = hotbarCount * slotSize + (hotbarCount - 1) * spacing;
    int hotbarX = screenWidth / 2 - hotbarWidth / 2;
    int hotbarY = screenHeight - slotSize - 24;

    // Draw currently held item name on left of hotbar (only when inventory is closed)
    if (!inventory.storageOpen)
    {
        int displaySlotIdx = inventory.selectedSlot >= 0 ? inventory.selectedSlot : inventory.selectedHotbar;
        if (displaySlotIdx >= 0 && displaySlotIdx < Inventory::HOTBAR_COUNT && inventory.slots[displaySlotIdx].type != ItemType::Empty)
        {
            const ItemStack& slot = inventory.slots[displaySlotIdx];
            const char* itemName = GetItemTypeName(slot.type);
            char label[64];
            if (slot.count > 1)
                snprintf(label, sizeof(label), "%s x%d", itemName, slot.count);
            else
                snprintf(label, sizeof(label), "%s", itemName);

            int labelX = hotbarX - MeasureText(label, 24) - 15;
            int labelY = hotbarY + 15;
            DrawText(label, labelX + 1, labelY + 1, 24, BLACK);
            DrawText(label, labelX, labelY, 24, RAYWHITE);
        }
    }
}
