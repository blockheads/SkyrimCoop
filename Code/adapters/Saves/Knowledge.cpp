#include <Forms/ActorValueInfo.h>
#include <Forms/EnchantmentItem.h>
#include <Forms/IngredientItem.h>
#include <Forms/TESObjectBOOK.h>
#include <Functions/Forms.h>
#include <RTTI.h>
#include <TES.h>
#include <adapters/Saves/Knowledge.h>
#include <span>

namespace Coop::Native
{
namespace
{
constexpr uint32_t kIngredientUse = 1u << 31;
constexpr uint16_t kEffects = 0xf;

template <class T> T* Lookup(uint32_t aId)
{
    auto* form = aId && aId < 0xff000000 ? TESForm::GetById(aId) : nullptr;
    return form ? Cast<T>(form) : nullptr;
}

bool SkillBook(const TESObjectBOOK& aBook)
{
    // A tome has a SpellItem pointer in the same union. Read only the skill range accepted by 17842.
    return !(aBook.flags & TESObjectBOOK::kSpell) && aBook.skill >= ActorValueInfo::kOneHanded &&
           aBook.skill <= ActorValueInfo::kEnchanting;
}

TESObjectBOOK* Book(uint32_t aId, BookKnowledge aKnown)
{
    auto* form = aId && aId < 0xff000000 ? TESForm::GetById(aId) : nullptr;
    if (!form || form->formType != FormType::Book || form->IsDeleted() || form->IsStillLoading())
        return nullptr;
    auto* book = static_cast<TESObjectBOOK*>(form);
    return aKnown.teachesSkill && !SkillBook(*book) ? nullptr : book;
}

bool SetKnown(std::span<const uint32_t> aIds, bool aKnown)
{
    // TESForm::SetPlayerKnows records the change without a learned popup.
    ENGINE_FUNCTION(setKnown, 14639);
    for (const auto id : aIds)
    {
        auto* enchantment = Lookup<EnchantmentItem>(id);
        if (!enchantment)
            return false;
        setKnown(enchantment, aKnown);
        if (((enchantment->formFlags & kPlayerKnows) != 0) != aKnown)
            return false;
    }
    return true;
}
} // namespace

bool ReadKnowledge(CharacterSheet& aSheet)
{
    const auto* data = ModManager::Get();
    if (!data)
        return false;
    aSheet.books.clear();
    for (const auto* book : data->books)
    {
        if (!book || !book->formID || book->IsTemporary() || book->IsDeleted())
            continue;
        const bool read = (book->flags & TESObjectBOOK::kRead) != 0;
        const bool skill = (book->flags & TESObjectBOOK::kSkill) && SkillBook(*book);
        if (read || skill)
            aSheet.books.emplace(book->formID, BookKnowledge{read, skill});
    }
    aSheet.ingredients.clear();
    aSheet.enchantments.clear();
    for (const auto* ingredient : data->ingredients)
    {
        if (!ingredient || !ingredient->formID || ingredient->IsTemporary())
            continue;
        const auto effects = static_cast<uint16_t>(ingredient->knownEffectFlags & kEffects);
        if (effects || ingredient->playerUses)
            aSheet.ingredients[ingredient->formID] = {effects, ingredient->playerUses};
    }
    for (const auto* enchantment : data->enchantments)
        if (enchantment && enchantment->formID && !enchantment->IsTemporary() &&
            (enchantment->formFlags & kPlayerKnows))
            aSheet.enchantments.push_back(enchantment->formID);
    return true;
}

bool HasKnowledgeForms(const CharacterSheet& aSheet)
{
    if (!ModManager::Get())
        return false;
    for (const auto& [id, known] : aSheet.books)
        if (!Book(id, known))
            return false;
    for (const auto& [id, known] : aSheet.ingredients)
        if (!Lookup<IngredientItem>(id))
            return false;
    for (const auto id : aSheet.enchantments)
        if (!Lookup<EnchantmentItem>(id))
            return false;
    return true;
}

bool ApplyKnowledge(const KnowledgeChanges& aChanges)
{
    for (const auto& [id, known] : aChanges.books)
    {
        auto* book = Book(id, known);
        if (!book)
            return false;
        // 17843/17844 save and load this byte. Never call Read, which grants the skill and fires events.
        const auto lesson = SkillBook(*book) ? TESObjectBOOK::kSkill : 0;
        const auto keep = book->flags & ~(TESObjectBOOK::kRead | lesson);
        book->flags = static_cast<uint8_t>(keep | (known.read ? TESObjectBOOK::kRead : 0) |
                                           (known.teachesSkill ? lesson : 0));
        book->MarkChanged(0x60);
    }
    for (const auto& [id, known] : aChanges.ingredients)
    {
        auto* ingredient = Lookup<IngredientItem>(id);
        if (!ingredient || known.effects > kEffects)
            return false;
        ingredient->knownEffectFlags =
            static_cast<uint16_t>((ingredient->knownEffectFlags & ~kEffects) | known.effects);
        ingredient->playerUses = known.uses;
        ingredient->MarkChanged(kIngredientUse);
    }
    return SetKnown(aChanges.forgetEnchantments, false) && SetKnown(aChanges.learnEnchantments, true);
}
} // namespace Coop::Native
