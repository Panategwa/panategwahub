#include "crafting.h"
#include "inventory.h"
#include "audio.h"

#include <cstdio>
#include <cstring>

static const Recipe RECIPES[] =
{
    {
        RecipeId::Campfire, "Campfire",
        "Place it with right-click. Rest by the fire to heal faster.",
        { { ItemType::Rock, 3 }, { ItemType::Stick, 2 } }, 2,
        ItemType::Campfire, 1
    },
    {
        RecipeId::Pickaxe, "Stone Pickaxe",
        "Select it, look at a boulder and left-click to break it into rocks.",
        { { ItemType::Rock, 4 }, { ItemType::Stick, 2 } }, 2,
        ItemType::Pickaxe, 1
    },
    {
        RecipeId::Block, "Stone Block",
        "Place it with right-click. Stack blocks to build and climb.",
        { { ItemType::Rock, 2 }, { ItemType::Empty, 0 } }, 1,
        ItemType::Block, 2
    },
    {
        RecipeId::Bandage, "Bandage",
        "Select it and press F: +10 health and stops bleeding. Hold E near a hurt friend to bandage them.",
        { { ItemType::Plant, 2 }, { ItemType::Stick, 1 } }, 2,
        ItemType::Bandage, 1
    },
    {
        RecipeId::Medkit, "Medkit",
        "Hold E near a fallen friend within 10 seconds of their death to revive them with 10 health.",
        { { ItemType::Bandage, 1 }, { ItemType::Herb, 1 } }, 2,
        ItemType::Medkit, 1
    },
};

const Recipe& GetRecipe(RecipeId id)
{
    return RECIPES[(int)id];
}

bool CanCraft(const Inventory& inventory, RecipeId id)
{
    const Recipe& recipe = GetRecipe(id);
    for (int i = 0; i < recipe.inputCount; i++)
    {
        if (CountResource(inventory, recipe.inputs[i].type) < recipe.inputs[i].count)
            return false;
    }
    return true;
}

bool CraftItem(Game& game, RecipeId id)
{
    const Recipe& recipe = GetRecipe(id);
    if (!CanCraft(game.inventory, id))
    {
        ShowGameMessage(game, "Not enough materials.");
        return false;
    }
    for (int i = 0; i < recipe.inputCount; i++)
        RemoveResource(game.inventory, recipe.inputs[i].type, recipe.inputs[i].count);

    if (!TryAddItem(game.inventory, recipe.output, recipe.outputCount))
    {
        // Give the materials back when the bag has no room for the result.
        for (int i = 0; i < recipe.inputCount; i++)
            TryAddItem(game.inventory, recipe.inputs[i].type, recipe.inputs[i].count);
        ShowGameMessage(game, "Your bag is full.");
        return false;
    }

    char notice[96];
    std::snprintf(notice, sizeof(notice), "Crafted %s", recipe.name);
    ShowGameMessage(game, notice);
    AudioPlay(GameSound::Craft);
    return true;
}

void ShowGameMessage(Game& game, const char* text)
{
    game.message = text ? text : "";
    game.messageTimer = 2.5f;
}
