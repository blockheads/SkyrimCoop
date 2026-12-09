#include <PlayerEvents.h>
#include <Events/EventDispatcher.h>
#include <core/PlayerFormChangeEvent.h>
#include <Forms/FormChanges.h>
#include <Forms/TESActorBase.h>
#include <Events.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <PlayerCharacter.h>
#include <VersionDb.h>
#include <core/World.h>

#include <atomic>
#include <HookSwitch.h>
#include <Functions/Forms.h>

namespace PlayerEvents
{
namespace
{
// The player's base form (TESNPC "Player").
constexpr uint32_t cPlayerBaseId = 0x7;

std::atomic<uint32_t> s_users{0};

void Raise(bool aSpellList = false) noexcept
{
    if (s_users.load(std::memory_order_relaxed))
        World::Post(PlayerFormChangeEvent{aSpellList});
}

// The base's spell list recorded (0x10, CHANGE_ACTOR_BASE_SPELLLIST): Actor::AddShout/RemoveShout (38718/38719).
void OnFormChange(const TESForm& acForm, uint32_t aFlags, bool aForced, bool aRecorded) noexcept
{
    constexpr uint32_t cSpellList = 0x10;
    if (aRecorded && !aForced && (aFlags & cSpellList) && acForm.formID == cPlayerBaseId)
        Raise(true);
}

struct RaceSink final : BSTEventSink<TESSwitchRaceCompleteEvent>
{
    BSTEventResult OnEvent(const TESSwitchRaceCompleteEvent* apEvent, const EventDispatcher<TESSwitchRaceCompleteEvent>*) override
    {
        if (apEvent && apEvent->subject && apEvent->subject == PlayerCharacter::Get())
            Raise();
        return BSTEventResult::kOk;
    }
};

RaceSink s_race;

// TESActorBaseData::SetLevel (14385): every level write (a level-up after its LevelIncrease event, advlevel, setlevel).
struct SetLevel : Hooks::Detour<14385>
{
    static void Hook(TESActorBaseData* apData, uint16_t aLevel)
    {
        Real(apData, aLevel);
        const auto* pForm = reinterpret_cast<const TESForm*>(reinterpret_cast<const uint8_t*>(apData) - offsetof(TESActorBase, actorData));
        if (pForm->formID == cPlayerBaseId)
            Raise();
    }
};

Hooks::Initializer s_playerHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<SetLevel>();
    });
} // namespace

void Start() noexcept
{
    auto* pEvents = EventDispatcherManager::Get();
    if (!pEvents || s_users++ != 0)
        return;
    pEvents->switchRaceCompleteEvent.RegisterSink(&s_race);
    if (!FormChanges::Watch(&OnFormChange))
        spdlog::error("PlayerEvents: no slot to watch the player's spell list");
}

void Stop() noexcept
{
    auto* pEvents = EventDispatcherManager::Get();
    if (!pEvents || !ReleaseUser(s_users))
        return;
    pEvents->switchRaceCompleteEvent.UnRegisterSink(&s_race);
    FormChanges::Unwatch(&OnFormChange);
}
} // namespace PlayerEvents
