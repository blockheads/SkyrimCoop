#include <AI/AIProcess.h>
#include <Camera/PlayerCamera.h>
#include <Effects/ActiveEffect.h>
#include <EquipManager.h>
#include <ExtraData/ExtraContainerChanges.h>
#include <ExtraData/ExtraHotkey.h>
#include <Forms/ActorValueInfo.h>
#include <Forms/SpellItem.h>
#include <Functions/Core.h>
#include <Magic/MagicCaster.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <SaveLoad.h>
#include <Utils.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Saves/FormState.h>
#include <adapters/Saves/Personal.h>
#include <adapters/Scripts/Body.h>
#include <adapters/World/GlobalForms.h>
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace Coop::Native
{
namespace
{
constexpr std::array<uint32_t, 3> kPools{ActorValueInfo::kHealth, ActorValueInfo::kMagicka, ActorValueInfo::kStamina};
constexpr auto kDamage = ActorValueOwner::ForceMode::DAMAGE;

bool Available(const PlayerCharacter& aPlayer)
{
    const auto* game = BGSSaveLoadGame::Get();
    return game && !game->IsSavingOrLoading() && PlayerCharacter::Get() == &aPlayer && !aPlayer.IsDeleted() &&
           !aPlayer.IsStillLoading();
}

uint32_t PluginId(const TESForm* apForm)
{
    return apForm && !apForm->IsTemporary() && !apForm->IsDeleted() ? apForm->formID : 0;
}

TESForm* Resolve(uint32_t aId)
{
    if (!aId || aId >= 0xff000000)
        return nullptr;
    auto* form = TESForm::GetById(aId);
    return PluginId(form) == aId && !form->IsStillLoading() ? form : nullptr;
}

bool FitsSlot(const TESForm& aForm, uint32_t aSlot)
{
    return aForm.formType == FormType::Spell || (aSlot == 2 && aForm.formType == FormType::Shout);
}

TESForm* Selected(const PlayerCharacter& aPlayer, uint32_t aSlot)
{
    if (aSlot == 2)
        return aPlayer.equippedShout;
    // 37652 prepares the selected spell's assets. With a process only equippedObject says what is held.
    return aPlayer.currentProcess ? aPlayer.currentProcess->equippedObject[aSlot] : aPlayer.magicItems[aSlot];
}

const ExtraHotkey* Hotkey(const ExtraDataList& aList)
{
    return static_cast<const ExtraHotkey*>(aList.GetByType(ExtraDataType::Hotkey));
}

std::vector<Favorite> ReadFavorites(const PlayerCharacter& aPlayer)
{
    std::vector<Favorite> result;
    const auto* changes = aPlayer.FindContainerChanges();
    if (!changes || !changes->entries)
        return result;
    for (const auto* row : *changes->entries)
    {
        if (!row || !row->form || row->form->IsDeleted() || !row->dataList)
            continue;
        for (auto* list : *row->dataList)
            if (const auto* key = list ? Hotkey(*list) : nullptr)
                if (auto stack = Stack(*row->form, list))
                    result.push_back({std::move(stack->item), key->hotkey});
    }
    return result;
}

// A numbered stack and a plain stack may share a base. Match the full key even after 16098 splits a list.
ExtraDataList* FindList(const PlayerCharacter& aPlayer, const StackKey& aStack, std::optional<int8_t> aKey)
{
    const auto* changes = aPlayer.FindContainerChanges();
    if (!changes || !changes->entries)
        return nullptr;
    for (const auto* row : *changes->entries)
    {
        if (!row || !row->form || !row->dataList)
            continue;
        for (auto* list : *row->dataList)
        {
            if (!list)
                continue;
            const auto* key = Hotkey(*list);
            if (aKey ? !key || key->hotkey != *aKey : key != nullptr)
                continue;
            if (const auto stack = Stack(*row->form, list); stack && stack->item == aStack)
                return list;
        }
    }
    return nullptr;
}

bool MarkFavorite(const PlayerCharacter& aPlayer, const Favorite& aFavorite)
{
    const auto& stack = aFavorite.stack;
    if (!stack.WellFormed() || aFavorite.key < -1 || aFavorite.key > 7)
        return false;
    const StackBase base(stack, &aPlayer);
    auto* form = base.Get();
    auto* changes = aPlayer.GetContainerChanges();
    if (!form || !changes)
        return false;
    const auto bag = ReadBag(stack.base);
    const auto carried = bag.find(stack);
    if (carried == bag.end())
        return false;
    auto* list = FindList(aPlayer, stack, std::nullopt);
    if (!list && !PlainStack(stack))
        return false;

    // InventoryChanges::SetFavorite takes the first list in the menu entry. Give it just this one.
    GameList<ExtraDataList> lists{};
    lists.entry.data = list;
    ExtraContainerChanges::Entry entry{form, list ? &lists : nullptr, carried->second};
    changes->SetFavorite(&entry, list);
    if (!Available(aPlayer) || ReadingItems())
        return false;
    auto* marked = FindList(aPlayer, stack, -1);
    if (!marked)
        return false;
    if (aFavorite.key >= 0)
        marked->SetHotkey(aFavorite.key);
    return true;
}

bool Timed(const ActiveEffect& aEffect, const PersonalChecks& aChecks)
{
    return aEffect.pSpell &&
           aChecks.running(aEffect.fElapsedSeconds, aEffect.fDuration, (aEffect.uiFlags & ActiveEffect::kDispelled) != 0);
}

uint8_t Index(const ActiveEffect& aEffect)
{
    const auto& entries = aEffect.pSpell->listOfEffects;
    if (entries.data && entries.length <= entries.capacity && aEffect.pEffect)
        for (uint32_t i = 0; i < entries.length && i < UINT8_MAX; ++i)
            if (entries[i] == aEffect.pEffect)
                return static_cast<uint8_t>(i);
    return UINT8_MAX;
}

bool Carryable(const MagicItem& aSpell, const PersonalChecks& aChecks)
{
    const auto& entries = aSpell.listOfEffects;
    if (!entries.data || !entries.length || entries.length > entries.capacity)
        return false;
    std::vector<Personal::SpellEffect> effects;
    for (const auto* item : entries)
    {
        const auto* setting = item ? item->pEffectSetting : nullptr;
        if (!setting)
            return false;
        effects.push_back({static_cast<uint32_t>(setting->eArchetype), setting->castType, setting->deliveryType});
    }
    return aChecks.carrySpell(effects);
}

// Dispel can run scripts. Keep only local effect numbers and find the live entry again before each edit.
std::vector<uint16_t> TimedIds(PlayerCharacter& aPlayer, const PersonalChecks& aChecks)
{
    std::vector<uint16_t> ids;
    if (auto* effects = aPlayer.GetActiveEffects())
        for (const auto* effect : *effects)
            if (effect && Timed(*effect, aChecks))
                ids.push_back(effect->usUniqueID);
    return ids;
}

ActiveEffect* FindTimed(PlayerCharacter& aPlayer, uint16_t aId, const PersonalChecks& aChecks)
{
    if (auto* effects = aPlayer.GetActiveEffects())
        for (auto* effect : *effects)
            if (effect && effect->usUniqueID == aId && Timed(*effect, aChecks))
                return effect;
    return nullptr;
}

MagicItem* RecastSpell(uint32_t aId, const std::map<uint32_t, std::map<uint8_t, float>>& aElapsed,
                       const PersonalChecks& aChecks)
{
    auto* form = Resolve(aId);
    auto* spell = form ? Cast<MagicItem>(form) : nullptr;
    const auto found = aElapsed.find(aId);
    if (!spell || found == aElapsed.end() || found->second.empty() ||
        found->second.rbegin()->first >= spell->listOfEffects.length || !Carryable(*spell, aChecks))
        return nullptr;
    return spell;
}

SpellItem* Power(uint32_t aId)
{
    auto* form = Resolve(aId);
    return form && form->formType == FormType::Spell ? Cast<SpellItem>(form) : nullptr;
}
} // namespace

std::array<uint32_t, 3> HeldMagic(const PlayerCharacter& aPlayer)
{
    std::array<uint32_t, 3> result{};
    for (uint32_t slot = 0; slot < result.size(); ++slot)
        if (const auto* form = Selected(aPlayer, slot); form && FitsSlot(*form, slot))
            result[slot] = PluginId(form);
    return result;
}

std::optional<PersonalCondition> ReadPersonalCondition(const PlayerCharacter& aPlayer)
{
    auto* camera = PlayerCamera::Get();
    if (!Available(aPlayer) || !camera)
        return {};
    PersonalCondition result;
    for (size_t i = 0; i < kPools.size(); ++i)
        result.damage[i] = aPlayer.GetActorValueModifier(kDamage, kPools[i]);
    result.firstPerson = camera->IsFirstPerson();
    return result;
}

std::optional<PersonalState> ReadPersonal(PlayerCharacter& aPlayer, const PersonalChecks& aChecks)
{
    const auto condition = ReadPersonalCondition(aPlayer);
    if (!condition)
        return {};
    PersonalState state;
    state.damage = condition->damage;
    state.firstPerson = condition->firstPerson;
    state.training = aPlayer.skillTrainingsThisLevel;
    auto counters = ReadCounters();
    if (!counters)
        return {};
    state.counters = std::move(*counters);
    state.scripts = ReadBodies(aChecks);
    const auto [left, right, voice] = HeldMagic(aPlayer);
    state.leftSpell = left;
    state.rightSpell = right;
    state.voice = voice;
    state.favorites = ReadFavorites(aPlayer);
    for (const auto type : {kMiscStats, kMagicFavorites, kPlayerControls})
        if (!FormState::SaveGlobal(type, state.globals[type]))
            return {};
    if (auto* effects = aPlayer.GetActiveEffects())
        for (const auto* effect : *effects)
        {
            if (!effect || !Timed(*effect, aChecks))
                continue;
            const auto id = PluginId(effect->pSpell);
            if (id && Carryable(*effect->pSpell, aChecks))
                state.effects.push_back({id, Index(*effect), effect->fElapsedSeconds, effect->fDuration});
        }
    for (const auto* power = aPlayer.powerCooldowns; power; power = power->pNext)
        if (const auto id = PluginId(power->pItem))
            state.cooldowns.emplace(id, power->seconds);
    return state;
}

bool SelectMagic(PlayerCharacter& aPlayer, uint32_t aSlot, uint32_t aForm)
{
    auto* manager = EquipManager::Get();
    if (aSlot > 2 || !manager || !Available(aPlayer) || !aPlayer.currentProcess || ReadingItems())
        return false;
    auto* form = aForm ? Resolve(aForm) : Selected(aPlayer, aSlot);
    if (!form || !FitsSlot(*form, aSlot))
        return !aForm; // An earlier operation may already have cleared both hands.
    if (form->IsDeleted() || form->IsStillLoading())
        return false;
    if (aSlot == 2)
    {
        ENGINE_FUNCTION(equipVoice, 38897);
        ENGINE_FUNCTION(clearVoice, 38904);
        (aForm ? equipVoice.Get() : clearVoice.Get())(manager, &aPlayer, form);
    }
    else
    {
        ENGINE_FUNCTION(equipSpell, 38896);
        ENGINE_FUNCTION(clearSpell, 38903);
        (aForm ? equipSpell.Get() : clearSpell.Get())(manager, &aPlayer, form, aSlot);
    }
    return true;
}

bool RestoreFavorites(const PlayerCharacter& aPlayer, std::span<const Favorite> aFavorites)
{
    if (!Available(aPlayer) || ReadingItems())
        return false;
    // Quest stacks can survive the inventory replacement with the save's hotkeys still on them.
    for (const auto& old : ReadFavorites(aPlayer))
        if (auto* list = FindList(aPlayer, old.stack, old.key))
            list->RemoveByType(ExtraDataType::Hotkey);
    for (const auto& item : aFavorites)
        if (!MarkFavorite(aPlayer, item))
            return false;
    return true;
}

bool RestoreGlobals(const PlayerCharacter& aPlayer, const PersonalState& aState, const PersonalChecks& aChecks)
{
    if (!Available(aPlayer) || !RestoreCounters(aState.counters))
        return false;
    RestoreBodies(aChecks, aState.scripts);
    for (const auto& [type, bytes] : aState.globals)
        if (!FormState::LoadGlobal(type, bytes))
            return false;
    return true;
}

bool RestoreEffects(PlayerCharacter& aPlayer, const Personal::Restore& aPlan, const PersonalChecks& aChecks)
{
    if (!Available(aPlayer) || !aPlayer.currentProcess || !aPlayer.currentProcess->middleProcess ||
        aPlan.casts.size() != aPlan.elapsed.size())
        return false;
    for (const auto step : aPlan.effects)
    {
        switch (step)
        {
        case Personal::EffectStep::Validate:
            if (!aPlan.casts.empty())
            {
                const auto* caster = aPlayer.GetMagicCaster(MagicSystem::INSTANT);
                if (!caster || caster->pCurrentSpell)
                    return false;
                for (const auto spell : aPlan.casts)
                    if (!RecastSpell(spell, aPlan.elapsed, aChecks))
                        return false;
            }
            break;
        case Personal::EffectStep::Dispel:
            for (const auto id : TimedIds(aPlayer, aChecks))
            {
                if (!Available(aPlayer))
                    return false;
                if (auto* effect = FindTimed(aPlayer, id, aChecks))
                    effect->Dispel(true);
            }
            break;
        case Personal::EffectStep::Recast:
            for (const auto id : aPlan.casts)
            {
                if (!Available(aPlayer))
                    return false;
                auto* spell = RecastSpell(id, aPlan.elapsed, aChecks);
                auto* caster = aPlayer.GetMagicCaster(MagicSystem::INSTANT);
                if (!spell || !caster || caster->pCurrentSpell)
                    return false;
                caster->CastSpellImmediate(spell, false, &aPlayer, 1.f, false, 0.f);
                if (!Available(aPlayer) || aPlayer.GetMagicCaster(MagicSystem::INSTANT) != caster)
                    return false;
                if (aChecks.finishCast(id, PluginId(caster->pCurrentSpell)))
                    caster->FinishCast();
            }
            break;
        case Personal::EffectStep::Timers:
            for (const auto id : TimedIds(aPlayer, aChecks))
            {
                if (!Available(aPlayer))
                    return false;
                auto* effect = FindTimed(aPlayer, id, aChecks);
                if (!effect)
                    continue;
                const auto saved = aPlan.elapsed.find(PluginId(effect->pSpell));
                if (saved == aPlan.elapsed.end())
                    continue;
                if (const auto elapsed = aChecks.resume(saved->second, Index(*effect), effect->fDuration))
                    effect->fElapsedSeconds = *elapsed;
                else
                    effect->Dispel(true);
            }
            break;
        }
    }
    return true;
}

bool RestoreCondition(PlayerCharacter& aPlayer, const PersonalState& aState, const std::array<float, 3>& aDeltas,
                      std::optional<bool> aFirstPerson)
{
    if (!Available(aPlayer) || !std::ranges::all_of(aDeltas, [](float aDelta) { return std::isfinite(aDelta); }))
        return false;
    for (const auto& [id, seconds] : aState.cooldowns)
        if (!Power(id) || !std::isfinite(seconds) || seconds < 0)
            return false;
    for (size_t i = 0; i < kPools.size(); ++i)
        if (aDeltas[i] != 0)
            EngineVirtual(aPlayer.actorValueOwner).ForceCurrent(kDamage, kPools[i], aDeltas[i]);

    if (!Available(aPlayer))
        return false;
    aPlayer.ClearPowerCooldowns();
    for (const auto& [id, seconds] : aState.cooldowns)
    {
        auto* power = Power(id);
        if (!power)
            return false;
        aPlayer.SetPowerCooldown(power, seconds);
    }
    aPlayer.skillTrainingsThisLevel = aState.training;
    if (aFirstPerson)
    {
        auto* camera = PlayerCamera::Get();
        if (!camera)
            return false;
        if (*aFirstPerson)
            camera->ForceFirstPerson();
        else
            camera->ForceThirdPerson();
    }
    return true;
}
} // namespace Coop::Native
