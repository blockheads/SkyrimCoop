#include <Events.h>
#include <Forms/ActorValueInfo.h>
#include <Functions/Progress.h>
#include <Interface/MenuOpenCloseEvent.h>
#include <Interface/UI.h>
#include <PlayerCharacter.h>
#include <TESObjectREFR.h>
#include <adapters/Saves/FormState.h>
#include <adapters/Saves/Progress.h>
#include <atomic>

namespace Coop::Native
{
namespace
{
// Events can run on engine threads and inside mutations. Only the revision crosses into the next frame.
std::atomic<uint64_t> s_revision, s_skillUses;
std::atomic<bool> s_watching;
void (*s_bagClosed)();

struct MenuChanges final : BSTEventSink<MenuOpenCloseEvent>
{
    BSTEventResult OnEvent(const MenuOpenCloseEvent* apEvent, const EventDispatcher<MenuOpenCloseEvent>*) override
    {
        if (!apEvent || apEvent->opening)
            return BSTEventResult::kOk;
        const auto& name = apEvent->menuName;
        if (s_bagClosed && (name.Is("InventoryMenu") || name.Is("FavoritesMenu") || name.Is("Crafting Menu") ||
                            name.Is("GiftMenu") || name.Is("BarterMenu") || name.Is("ContainerMenu")))
            s_bagClosed();
        if (name.Is("RaceSex Menu") || name.Is("InventoryMenu") || name.Is("MagicMenu") || name.Is("FavoritesMenu") ||
            name.Is("Crafting Menu") || name.Is("Book Menu") || name.Is("Training Menu") || name.Is("StatsMenu") ||
            name.Is("ContainerMenu") || name.Is("BarterMenu"))
            SignalProgress();
        return BSTEventResult::kOk;
    }
};

struct RaceChanges final : BSTEventSink<TESSwitchRaceCompleteEvent>
{
    BSTEventResult OnEvent(const TESSwitchRaceCompleteEvent* apEvent,
                           const EventDispatcher<TESSwitchRaceCompleteEvent>*) override
    {
        if (apEvent && apEvent->subject && apEvent->subject->formID == kPlayerRef)
            SignalProgress();
        return BSTEventResult::kOk;
    }
};

template <class T> struct StoryChanges final : BSTEventSink<T>
{
    BSTEventResult OnEvent(const T* apEvent, const EventDispatcher<T>*) override
    {
        if (apEvent)
            SignalProgress();
        return BSTEventResult::kOk;
    }
};

// 38826 (Actor::SelectSpell) and 38770 (the voice) raise TESEquipEvent only when a selection changes.
struct MagicChanges final : BSTEventSink<TESEquipEvent>
{
    BSTEventResult OnEvent(const TESEquipEvent* apEvent, const EventDispatcher<TESEquipEvent>*) override
    {
        if (!apEvent || !apEvent->actor || apEvent->actor->formID != kPlayerRef)
            return BSTEventResult::kOk;
        const auto* form = TESForm::GetById(apEvent->baseObject);
        if (form && (form->formType == FormType::Spell || form->formType == FormType::Shout))
            SignalProgress();
        return BSTEventResult::kOk;
    }
};

MenuChanges s_menus;
MagicChanges s_magic;
RaceChanges s_races;
StoryChanges<LevelIncreaseEvent> s_levels;
StoryChanges<SkillIncreaseEvent> s_skills;
StoryChanges<SpellsLearnedEvent> s_spells;
StoryChanges<DragonSoulsGainedEvent> s_souls;

// Each getter returns Skyrim's process-wide dispatcher.
ENGINE_FUNCTION(s_levelSource, 40319);
ENGINE_FUNCTION(s_skillSource, 40320);
ENGINE_FUNCTION(s_spellSource, 38874);
ENGINE_FUNCTION(s_soulSource, 38520);
} // namespace

void SetBagClosed(void (*aClosed)()) noexcept
{
    s_bagClosed = aClosed;
}

bool WatchProgress()
{
    if (s_watching)
        return true;
    auto* ui = UI::Get();
    auto* events = EventDispatcherManager::Get();
    if (!ui || !events)
        return false;

    ui->MenuOpenCloseSource()->RegisterSink(&s_menus);
    events->switchRaceCompleteEvent.RegisterSink(&s_races);
    events->equipEvent.RegisterSink(&s_magic);
    s_levelSource()->RegisterSink(&s_levels);
    s_skillSource()->RegisterSink(&s_skills);
    s_spellSource()->RegisterSink(&s_spells);
    s_soulSource()->RegisterSink(&s_souls);
    s_watching = true;
    return true;
}

void StopWatchingProgress()
{
    if (!s_watching.exchange(false))
        return;
    if (auto* ui = UI::Get())
        ui->MenuOpenCloseSource()->UnRegisterSink(&s_menus);
    if (auto* events = EventDispatcherManager::Get())
    {
        events->switchRaceCompleteEvent.UnRegisterSink(&s_races);
        events->equipEvent.UnRegisterSink(&s_magic);
    }
    s_levelSource()->UnRegisterSink(&s_levels);
    s_skillSource()->UnRegisterSink(&s_skills);
    s_spellSource()->UnRegisterSink(&s_spells);
    s_soulSource()->UnRegisterSink(&s_souls);
}

void ActorBaseChanged(uint32_t aForm, uint32_t aFlags, bool aRecorded) noexcept
{
    if (aRecorded && aForm == 7 && (aFlags & FormState::kBaseFlags))
        SignalProgress();
}

void SignalProgress() noexcept
{
    if (s_watching)
        ++s_revision;
}

void SkillUsed(int32_t aSkill, float aExperience) noexcept
{
    if (s_watching && aExperience > 0 && aSkill >= ActorValueInfo::kOneHanded && aSkill <= ActorValueInfo::kEnchanting)
        ++s_skillUses;
}

std::optional<SkillExperience> ReadPractice() noexcept
{
    const auto* player = PlayerCharacter::Get();
    const auto* skills = player && player->pSkills ? *player->pSkills : nullptr;
    if (!skills || player->IsStillLoading() || player->IsDeleted())
        return {};
    SkillExperience result{};
    static_assert(Skills::kTotal == result.size());
    for (size_t i = 0; i < result.size(); ++i)
        result[i] = skills->skills[i].xp;
    return result;
}

uint64_t SkillUses() noexcept
{
    return s_skillUses.load();
}

uint64_t ProgressRevision() noexcept
{
    return s_revision.load();
}
} // namespace Coop::Native
