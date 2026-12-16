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
#include <join/CharacterTypes.h>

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
        static constexpr std::pair<std::string_view, ProgressMenu> names[]{
            {"InventoryMenu", ProgressMenu::Inventory}, {"FavoritesMenu", ProgressMenu::Favorites},
            {"Crafting Menu", ProgressMenu::Crafting}, {"GiftMenu", ProgressMenu::Gift},
            {"BarterMenu", ProgressMenu::Barter}, {"ContainerMenu", ProgressMenu::Container},
            {"RaceSex Menu", ProgressMenu::Race}, {"MagicMenu", ProgressMenu::Magic},
            {"Book Menu", ProgressMenu::Book}, {"Training Menu", ProgressMenu::Training},
            {"StatsMenu", ProgressMenu::Stats}};
        for (const auto& [name, menu] : names)
        {
            if (!apEvent->menuName.Is(name))
                continue;
            const auto signals = MenuSignals::Closed(menu);
            if (signals.bag && s_bagClosed)
                s_bagClosed();
            if (signals.progress)
                SignalProgress();
            break;
        }
        return BSTEventResult::kOk;
    }
};

struct RaceChanges final : BSTEventSink<TESSwitchRaceCompleteEvent>
{
    BSTEventResult OnEvent(const TESSwitchRaceCompleteEvent* apEvent,
                           const EventDispatcher<TESSwitchRaceCompleteEvent>*) override
    {
        if (apEvent && apEvent->subject && apEvent->subject->formID == 0x14)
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

MenuChanges s_menus;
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
        events->switchRaceCompleteEvent.UnRegisterSink(&s_races);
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
