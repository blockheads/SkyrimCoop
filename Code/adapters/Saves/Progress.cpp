#include <Effects/ActiveEffect.h>
#include <Events.h>
#include <Forms/ActorValueInfo.h>
#include <Forms/SpellItem.h>
#include <Forms/TESNPC.h>
#include <Interface/MenuOpenCloseEvent.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <adapters/Actors/Appearance.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Saves/Personal.h>
#include <adapters/Saves/Progress.h>
#include <adapters/Saves/Talents.h>
#include <atomic>
#include <utility>

namespace Coop::Native
{
namespace
{
// Menu callbacks may run on the UI thread. A failed read must not consume a close.
struct MenuChanges final : BSTEventSink<MenuOpenCloseEvent>
{
    std::atomic<uint64_t> menus{}, raceMenus{};

    BSTEventResult OnEvent(const MenuOpenCloseEvent* apEvent, const EventDispatcher<MenuOpenCloseEvent>*) override
    {
        if (!apEvent || apEvent->opening)
            return BSTEventResult::kOk;
        const auto& name = apEvent->menuName;
        if (name.Is("RaceSex Menu"))
            ++raceMenus;
        else if (name.Is("InventoryMenu") || name.Is("MagicMenu") || name.Is("FavoritesMenu") ||
                 name.Is("Crafting Menu") || name.Is("Book Menu") || name.Is("Training Menu") || name.Is("StatsMenu") ||
                 name.Is("ContainerMenu") || name.Is("BarterMenu"))
            ++menus;
        return BSTEventResult::kOk;
    }
};

MenuChanges s_changes;
bool s_watching{};
} // namespace

bool WatchProgress()
{
    auto* ui = UI::Get();
    if (!ui)
        return false;
    if (!s_watching)
        ui->MenuOpenCloseSource()->RegisterSink(&s_changes);
    s_watching = true;
    return true;
}

void StopWatchingProgress()
{
    if (auto* ui = UI::Get(); ui && s_watching)
        ui->MenuOpenCloseSource()->UnRegisterSink(&s_changes);
    s_watching = false;
}

std::optional<ProgressFacts> ReadProgress()
{
    static const BSFixedString raceMenu("RaceSex Menu");
    static const BSFixedString loading("Loading Menu");
    static const BSFixedString mainMenu("Main Menu");
    const auto* ui = UI::Get();
    auto* player = PlayerCharacter::Get();
    if (!player || !ui || ui->GetMenuOpen(loading) || ui->GetMenuOpen(mainMenu) || ui->GetMenuOpen(raceMenu))
        return {};
    const auto condition = ReadPersonalCondition(*player);
    if (!condition || !player->currentProcess || !InWorld())
        return {};
    const auto* skills = player->pSkills ? *player->pSkills : nullptr;
    const auto* base = player->baseForm;
    if (!skills || !base || base->formID != 7 || base->formType != FormType::Npc || base->IsStillLoading())
        return {};

    ProgressFacts facts;
    facts.menus = s_changes.menus.load();
    facts.raceMenus = s_changes.raceMenus.load();
    facts.looks = ReadLooks(*static_cast<const TESNPC*>(base));
    facts.level = player->GetLevel();
    facts.perkPoints = player->perkPoints;
    facts.training = player->skillTrainingsThisLevel;
    facts.experience = skills->xp;
    static_assert(Skills::kTotal == facts.skills.size());
    for (size_t i = 0; i < facts.skills.size(); ++i)
    {
        const auto& skill = skills->skills[i];
        facts.skills[i] = {skill.level, skill.xp, skill.levelThreshold, skills->legendaryLevels[i]};
    }
    using Value = ActorValueInfo;
    facts.souls = player->GetActorValue(Value::kDragonSouls);
    facts.permanent = {player->GetActorPermanentValue(Value::kHealth), player->GetActorPermanentValue(Value::kMagicka),
                       player->GetActorPermanentValue(Value::kStamina),
                       player->GetActorPermanentValue(Value::kCarryWeight)};

    // Read only the learned lists. ReadCharacter owns the actual save and portable form checks.
    CharacterSheet learned;
    if (!ReadLearned(*player, learned))
        return {};
    facts.perks = std::move(learned.perks);
    facts.spells = std::move(learned.spells);
    facts.words = std::move(learned.words);
    facts.magic = HeldMagic(*player);
    facts.damage = condition->damage;
    facts.firstPerson = condition->firstPerson;
    if (auto* effects = player->GetActiveEffects())
        for (const auto* effect : *effects)
            if (effect && effect->pSpell && effect->fDuration > 0 && effect->fElapsedSeconds < effect->fDuration)
                facts.effects.emplace(effect->usUniqueID, effect->fElapsedSeconds);
    for (const auto* power = player->powerCooldowns; power; power = power->pNext)
        if (power->pItem && !power->pItem->IsTemporary())
            facts.cooldowns.emplace(power->pItem->formID, power->seconds);
    return facts;
}
} // namespace Coop::Native
