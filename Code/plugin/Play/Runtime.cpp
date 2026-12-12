#include <ContainerEvents.h>
#include <Intercepts/Actors.h>
#include <Intercepts/Graphs.h>
#include <Intercepts/Pickup.h>
#include <LoadGameEvents.h>
#include <Play/GameInput.h>
#include <Play/Runtime.h>
#include <adapters/Animation/GraphInternalState.h>
#include <adapters/Animation/PlayerAnimation.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Players/PlayerCopies.h>
#include <atomic>
#include <copy/rules/Representation.h>
#include <game/Game.h>
#include <inventory/rules/Take.h>
#include <spdlog/spdlog.h>

namespace Coop::Runtime
{
namespace
{
Native::PlayerCopies s_players;
Native::PlayerAnimation s_animation(s_players, {&Hooks::UpdateGraph, &Hooks::SendGraphEvent, &Hooks::GeneratePose});
Native::PlacedItems s_inventory(&Hooks::GrantedPickup);
std::atomic<std::shared_ptr<GameInput>> s_input;
constexpr uint32_t kPlayer = 0x14;

bool Intercept(const TESObjectREFR* apObject, int32_t aCount)
{
    const auto queue = s_input.load();
    if (!queue || queue->replaced)
        return false;
    const auto id = Native::PlacedId(apObject);
    if (!id)
        return false;
    if (aCount > 0)
        queue->pickups.Post(*id);
    return true;
}

bool AfterActivate(bool aBefore, bool aAfter, bool aPending)
{
    const auto queue = s_input.load();
    if (!queue || queue->replaced || aBefore == aAfter)
        return false;
    if (aAfter)
        s_inventory.HoldAttempted();
    return ConsumeFailedHold(aBefore, aAfter, aPending, Native::Target().has_value());
}

void WorldChanged()
{
    if (const auto input = s_input.load())
        input->replaced = true;
}

void Appeared(uint32_t aForm)
{
    if (const auto input = s_input.load())
        input->appeared.Post(SubjectId{aForm});
}

void Changed(uint32_t aActor, uint32_t aBase)
{
    if (aActor != kPlayer)
        return;
    if (const auto input = s_input.load())
        input->changed.Post(ItemId{aBase});
}

bool SuppressAi(const Actor* apActor)
{
    return !AllowEngineActivity(s_players.Owns(apActor), Activity::Ai);
}

bool SuppressDamage(const Actor* apActor)
{
    return !AllowEngineActivity(s_players.Owns(apActor), Activity::Damage);
}

bool UpdateCopy(Actor* apActor)
{
    if (!SuppressAi(apActor))
        return false;
    Native::Upkeep(*apActor);
    return true;
}

bool ChoosePackage(Actor* apActor)
{
    if (!SuppressAi(apActor))
        return false;
    Native::KeepIdlePackage(*apActor);
    return true;
}

void Moved(uint32_t aFrom, uint32_t aTo, uint32_t aBase)
{
    if (aFrom == kPlayer || aTo == kPlayer)
        Changed(kPlayer, aBase);
}
} // namespace

void ConnectHooks()
{
    ContainerEvents::Configure(&Moved, &Changed);
    Hooks::SetActorCallbacks({.combat = &SuppressAi,
                              .damage = &SuppressDamage,
                              .update = &UpdateCopy,
                              .package = &ChoosePackage,
                              .move = [](Actor* apActor, float aDelta) { return s_players.Step(apActor, aDelta); }});
    Hooks::SetGraphCallbacks(
        {.update = [](BShkbAnimationGraph* apGraph, BSAnimationUpdateData* apData,
                      void* apScratch) { return s_animation.Update(apGraph, apData, apScratch); },
         .step = &Native::PlayerAnimation::Step,
         .match = &Native::PlayerAnimation::Match,
         .scene = [](BSSynchronizedClipGenerator* apClip, const hkbContext& aContext, float aStep,
                     Engine::SignatureOf<63050>* apReal) { s_animation.Scene(apClip, aContext, aStep, apReal); },
         .event = [](BShkbAnimationGraph* apGraph,
                     const BSFixedString* apEvent) { return s_animation.Event(apGraph, apEvent); },
         .generate = [](BShkbAnimationGraph* apGraph) { s_animation.Generate(apGraph); },
         .load = [](Actor* apActor, const void* apManager, uint32_t aSlot,
                    const BSFixedString* apEvent) { s_animation.Load(apActor, apManager, aSlot, apEvent); },
         .forget = [](const void* apManager) { s_animation.Forget(apManager); },
         .restoreWalk = &GraphInternalState::RestoreWalk,
         .clone = &Native::PlayerAnimation::Clone});
    Hooks::SetPickupCallbacks(&Intercept, &AfterActivate);
    LoadGameEvents::Configure(&WorldChanged, &Appeared);
}

bool Ready()
{
    return Native::InWorld();
}

GamePorts Ports()
{
    return {.inventory = s_inventory, .copies = &s_players, .movement = &s_players, .animation = &s_animation};
}

void Attach(std::shared_ptr<GameInput> aInput)
{
    if (aInput)
    {
        LoadGameEvents::Start();
        ContainerEvents::Start();
    }
    s_input.store(std::move(aInput));
}

Native::ClipStatus PendingClips()
{
    return s_animation.Clips();
}

bool FinishFileJobs()
{
    const bool idle = s_animation.ReapAndCheckIdle();
    static bool delayed{};
    const auto status = PendingClips();
    const bool overdue = status.oldestMs >= 5000;
    if (overdue && !delayed)
        spdlog::warn("Animation file read waiting {} ms ({} pending, {} detached)", status.oldestMs, status.pending,
                     status.detached);
    delayed = overdue;
    return idle;
}

void Stop()
{
    Attach(nullptr);
    ContainerEvents::Stop();
    LoadGameEvents::Stop();
}
} // namespace Coop::Runtime
