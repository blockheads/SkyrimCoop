#include "Forms/AlchemyItem.h"

#include <BGSCreatedObjectManager.h>
#include <core/ItemIds.h>
#include <RTTI.h>
#include <VersionDb.h>
#include <Functions/SaveLoad.h>
#include <ItemCalls.h>

std::optional<Recipe> CreatedItems::RecipeOf(uint32_t aFormId) noexcept
{
    return ItemCalls::PotionRecipeOf(TESForm::GetById(aFormId));
}

uint32_t CreatedItems::Make(const Recipe& acRecipe) noexcept
{
    const AlchemyItem* pMade = ItemCalls::MakePotion(acRecipe);
    return pMade ? pMade->formID : 0;
}
