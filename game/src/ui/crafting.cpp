#include "crafting.h"
#include "../systems/crafting.h"
#include "../systems/inventory.h"
#include "ui.h"

#include <cstdio>

static Color GetRecipeColor(ItemType type)
{
    switch (type)
    {
        case ItemType::Campfire: return Color{ 255, 150, 40, 255 };
        case ItemType::Pickaxe: return Color{ 120, 135, 160, 255 };
        case ItemType::Block: return Color{ 175, 175, 182, 255 };
        case ItemType::Bandage: return Color{ 236, 232, 220, 255 };
        case ItemType::Medkit: return Color{ 215, 65, 65, 255 };
        default: return Color{ 140, 140, 140, 255 };
    }
}

static const char* GetRecipeLetter(ItemType type)
{
    switch (type)
    {
        case ItemType::Campfire: return "C";
        case ItemType::Pickaxe: return "K";
        case ItemType::Block: return "B";
        case ItemType::Bandage: return "D";
        case ItemType::Medkit: return "+";
        default: return "?";
    }
}

void DrawCraftingOverlay(Game& game, int screenWidth, int screenHeight)
{
    const int panelW = 1180;
    const int rowH = 112;
    const int rowGap = 16;
    const int headerH = 114;
    const int footerH = 70;
    const int recipeCount = (int)RecipeId::Count;
    const int panelH = headerH + recipeCount * (rowH + rowGap) + footerH;

    Rectangle panel = {
        (float)((screenWidth - panelW) / 2),
        (float)((screenHeight - panelH) / 2),
        (float)panelW,
        (float)panelH
    };

    DrawRectangle(0, 0, screenWidth, screenHeight, Color{ 0, 0, 0, 120 });
    DrawPanelBox(panel, Color{ 20, 26, 46, 248 }, Color{ 110, 136, 194, 255 }, 0.04f, 3.0f);

    DrawText("Crafting", (int)panel.x + 32, (int)panel.y + 16, 42, RAYWHITE);
    const char* hint = "Press C to close";
    DrawText(hint, (int)(panel.x + panelW - 32 - MeasureText(hint, 26)), (int)panel.y + 24, 26, Color{ 180, 195, 225, 255 });
    DrawText("Gather rocks, sticks and plants in the world, then turn them into useful things.",
        (int)panel.x + 32, (int)panel.y + 70, 23, Color{ 180, 195, 225, 255 });

    // Any rock counts as Rock and any stick, twig or branch counts as Stick.
    auto CountForRecipe = [&](ItemType ingredient) -> int {
        int total = 0;
        for (int s = 0; s < Inventory::SLOT_COUNT; s++)
        {
            const ItemStack& slot = game.inventory.slots[s];
            if (slot.type == ItemType::Empty || slot.count <= 0)
                continue;
            if (slot.type == ingredient ||
                (ingredient == ItemType::Rock && GetItemFamily(slot.type) == ItemFamily::Rock) ||
                (ingredient == ItemType::Stick && GetItemFamily(slot.type) == ItemFamily::Stick) ||
                (ingredient == ItemType::Plant && GetItemFamily(slot.type) == ItemFamily::Plant))
                total += slot.count;
        }
        return total;
    };

    int y = (int)panel.y + headerH;
    for (int i = 0; i < recipeCount; i++)
    {
        RecipeId id = (RecipeId)i;
        const Recipe& recipe = GetRecipe(id);
        bool canCraft = CanCraft(game.inventory, id);

        Rectangle row = { panel.x + 24, (float)y, (float)(panelW - 48), (float)rowH };
        DrawRectangleRounded(row, 0.16f, 8, Color{ 34, 42, 66, 255 });
        DrawRectangleRoundedLinesEx(row, 0.16f, 8, 1.5f, Color{ 72, 90, 130, 255 });

        // Result icon
        Rectangle icon = { row.x + 20, row.y + 22, 68, 68 };
        DrawRectangleRec(icon, GetRecipeColor(recipe.output));
        DrawRectangleLinesEx(icon, 2.0f, Color{ 20, 24, 34, 255 });
        DrawText(GetRecipeLetter(recipe.output), (int)icon.x + 22, (int)icon.y + 14, 38, BLACK);
        if (recipe.outputCount > 1)
        {
            const char* countText = TextFormat("x%d", recipe.outputCount);
            DrawText(countText, (int)(row.x + 20), (int)(row.y + 92), 17, Color{ 190, 200, 220, 255 });
        }

        // Name and description
        DrawText(recipe.name, (int)row.x + 108, (int)row.y + 10, 32, RAYWHITE);
        DrawText(recipe.description, (int)row.x + 108, (int)row.y + 50, 20, Color{ 200, 210, 228, 255 });

        // Materials: "Needs: 3 Rock (have 1)   2 Stick (have 5)"
        int mx = (int)row.x + 108;
        int my = (int)row.y + 82;
        const char* needs = "Needs:";
        DrawText(needs, mx, my, 20, Color{ 180, 195, 225, 255 });
        mx += MeasureText(needs, 20) + 8;
        for (int k = 0; k < recipe.inputCount; k++)
        {
            const RecipeIngredient& ingredient = recipe.inputs[k];
            int have = CountForRecipe(ingredient.type);
            bool enough = have >= ingredient.count;
            char part[80];
            std::snprintf(part, sizeof(part), "%d %s (have %d)", ingredient.count, GetItemTypeName(ingredient.type), have);
            DrawText(part, mx, my, 20, enough ? Color{ 150, 235, 150, 255 } : Color{ 245, 135, 135, 255 });
            mx += MeasureText(part, 20) + 22;
        }

        // Craft button
        Rectangle craftBtn = { row.x + row.width - 190, row.y + 30, 165, 56 };
        bool clicked = DrawUiButton(craftBtn, "Craft",
            canCraft ? Color{ 150, 220, 150, 255 } : Color{ 120, 124, 136, 255 });
        if (clicked && canCraft)
        {
            CraftItem(game, id);
        }

        y += rowH + rowGap;
    }

    if (!game.message.empty())
    {
        int textWidth = MeasureText(game.message.c_str(), 24);
        DrawText(game.message.c_str(), (int)(panel.x + panelW / 2 - textWidth / 2), y + 8, 24, Color{ 255, 220, 140, 255 });
    }
}
