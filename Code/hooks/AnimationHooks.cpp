#include <animation/GraphStream.h>
#include <core/Counters.h>

#include <References.h>

#include <Forms/BGSAction.h>
#include <Forms/TESIdleForm.h>

#include <Values/ActionEvent.h>

#include <ActorActions.h>
#include <Animation/ActorMediator.h>
#include <Animation/TESActionData.h>

#include <Misc/BSFixedString.h>
#include <Misc/ActorState.h>

#include <core/World.h>
#include <Bridges/AnimationBody.h>
#include <Utils.h>
#include <animation/ActionRules.h>
#include <animation/ReplayCapture.h>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <ScopedSet.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/References.h>
#include <PlayerCharacter.h>
#include <ActorExtension.h>

// TODO: make scoped override
thread_local bool g_forceAnimation = false;
// The local player's own action under way: a paired one (a kill move) starts its partner's half inside it.
thread_local bool s_playerAction = false;
// A replayed action under way: its owner's game judged it.
thread_local bool s_replayedAction = false;

namespace
{
struct PerformAction : Hooks::Detour<38949>
{
    static uint8_t Hook(ActorMediator* apThis, TESActionData* apAction)
    {
        auto pActor = apAction->actor;
        const auto pExtension = ExtensionOf(*static_cast<Actor*>(pActor));
        const auto cTaking = ActionRules::Before({
            .Copy = pExtension->IsCopy(),
            .Forced = g_forceAnimation,
            .PlayerActing = s_playerAction,
            .TargetIsThisPlayer = apAction->target == PlayerCharacter::Get(),
            .Replaying = s_replayedAction,
        });
        if (!cTaking.Take)
            return 0;

        ActionEvent action;
        action.State1 = pActor->actorState.flags1;
        action.State2 = pActor->actorState.flags2;
        action.Type = apAction->unkInput | (apAction->someFlag ? 0x4 : 0);
        action.Tick = World::FrameTick(); // the frame's, as its movement is stamped (S10)
        action.ActorId = pActor->formID;
        action.ActionId = apAction->action->formID;
        action.TargetId = apAction->target ? apAction->target->formID : 0;

        action.GraphRandom = pActor->GetGraphRandom();

        const auto cOutcome = [&] {
            const ScopedSet cPlayerAction(s_playerAction, s_playerAction || pActor == PlayerCharacter::Get());
            return ReplayCapture::Run(apAction->someFlag, [&] { return Real(apThis, apAction); });
        }();
        const auto res = cOutcome.Result;

        // A resolved idle query selected an animation but never performed it (38949).
        if (!cOutcome.Capture)
            return res;

        action.EventName = apAction->eventName.AsAscii();
        action.TargetEventName = apAction->targetEventName.AsAscii();
        action.StateAfter1 = pActor->actorState.flags1;
        action.StateAfter2 = pActor->actorState.flags2;
        action.IdleId = apAction->idleForm ? apAction->idleForm->formID : 0;

        const bool cOwn = !g_forceAnimation && !cTaking.PairHalf;
        // Its graph writes (39004: a refused TurnStop sets iSyncTurnState) reach a copy in its owner's stream.
        if (!res && cOwn)
            spdlog::debug("Owner {:X} action {:X} '{}' refused by the engine, not sent", pActor->formID, action.ActionId, action.EventName);

        const auto cAfter = ActionRules::After({
            .Captured = true,
            .Accepted = res != 0,
            .Forced = g_forceAnimation,
            .PairHalf = cTaking.PairHalf,
        });
        if (cAfter.Record)
        {
            // What this actor's graph last took, owner or copy (see copy/Animation for a copy).
            pExtension->LatestAnimation.Write(action);
            if (apAction->action->formID == 0x132AF)
                pExtension->LatestWeapEquipAnimation.Write(action);
        }
        if (cAfter.Send)
        {
            if (ActorState::LifeStateOf(action.State1) == ActorState::kLifeDying)
                spdlog::debug("Owner {:X} death action {:X} '{}'", pActor->formID, action.ActionId, action.EventName);
            World::Post(action);
        }
        return res;
    }
};

Hooks::Initializer s_animationHook(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<PerformAction>();
    });
} // namespace

bool ActorActions::Force(TESActionData* apAction) noexcept
{
    ENGINE_FUNCTION(PerformComplexAction, 38953);

    uint8_t result = 0;

    auto pActor = static_cast<Actor*>(apAction->actor);
    if (!pActor || EngineVirtual(pActor->animationGraphHolder).IsReady())
    {
        const ScopedSet cScope(s_replayedAction, true);
        result = PerformComplexAction(ActorMediator::Get(), apAction);
    }

    return result;
}
