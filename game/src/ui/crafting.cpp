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
        default: return "?";
    }
}

void DrawCraftingOverlay(Game& game, int screenWidth, int screenHeight)
{
    const int panelW = 1000;
    const int rowH = 104;
    const int rowGap = 14;
    const int headerH = 104;
    const int footerH = 62;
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

    DrawText("Crafting", (int)panel.x + 28, (int)panel.y + 18, 36, RAYWHITE);
    const char* hint = "Press C to close";
    DrawText(hint, (int)(panel.x + panelW - 28 - MeasureText(hint, 22)), (int)panel.y + 26, 22, Color{ 170, 185, 215, 255 });
    DrawText("Gather rocks, sticks and plants in the world, then turn them into useful things.",
        (int)panel.x + 28, (int)panel.y + 64, 20, Color{ 170, 185, 215, 255 });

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
        Rectangle icon = { row.x + 18, row.y + 22, 60, 60 };
        DrawRectangleRec(icon, GetRecipeColor(recipe.output));
        DrawRectangleLinesEx(icon, 2.0f, Color{ 20, 24, 34, 255 });
        DrawText(GetRecipeLetter(recipe.output), (int)icon.x + 18, (int)icon.y + 14, 32, BLACK);
        if (recipe.outputCount > 1)
        {
            const char* countText = TextFormat("x%d", recipe.outputCount);
            DrawText(countText, (int)(row.x + 18), (int)(row.y + 82), 16, Color{ 190, 200, 220, 255 });
        }

        // Name and description
        DrawText(recipe.name, (int)row.x + 96, (int)row.y + 12, 28, RAYWHITE);
        DrawText(recipe.description, (int)row.x + 96, (int)row.y + 46, 18, Color{ 190, 200, 220, 255 });

        // Materials: "Needs: 3 Rock (have 1)   2 Stick (have 5)"
        int mx = (int)row.x + 96;
        int my = (int)row.y + 74;
        const char* needs = "Needs:";
        DrawText(needs, mx, my, 18, Color{ 170, 185, 215, 255 });
        mx += MeasureText(needs, 18) + 8;
        for (int k = 0; k < recipe.inputCount; k++)
        {
            const RecipeIngredient& ingredient = recipe.inputs[k];
            int have = CountForRecipe(ingredient.type);
            bool enough = have >= ingredient.count;
            char part[80];
            std::snprintf(part, sizeof(part), "%d %s (have %d)", ingredient.count, GetItemTypeName(ingredient.type), have);
            DrawText(part, mx, my, 18, enough ? Color{ 140, 225, 140, 255 } : Color{ 240, 130, 130, 255 });
            mx += MeasureText(part, 18) + 22;
        }

        // Craft button
        Rectangle craftBtn = { row.x + row.width - 170, row.y + 28, 150, 50 };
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
