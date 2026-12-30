#pragma once
#include "game.h"

enum class RecipeId
{
    Campfire = 0,
    Pickaxe,
    Block,
    Bandage,
    Medkit,
    Count
};

struct RecipeIngredient
{
    ItemType type;
    int count;
};

struct Recipe
{
    RecipeId id;
    const char* name;
    const char* description;
    RecipeIngredient inputs[2];
    int inputCount;
    ItemType output;
    int outputCount;
};

const Recipe& GetRecipe(RecipeId id);
bool CanCraft(const Inventory& inventory, RecipeId id);
bool CraftItem(Game& game, RecipeId id);

// Shows a short notice on the game screen for a few seconds.
void ShowGameMessage(Game& game, const char* text);
