#include <Actor.h>
#include <PlayerCharacter.h>
#include <Intercepts/Followers.h>
#include <Play/Followers.h>
#include <Play/Inputs.h>
#include <adapters/Dialogue/Conversations.h>
#include <adapters/Followers/Companions.h>
#include <adapters/Scripts/Dispatch.h>
#include <followers/rules/Company.h>
#include <game/GameInput.h>

namespace Coop::Runtime
{
namespace
{
Native::Companions* s_party{};
Native::Conversations* s_dialogue{};
std::shared_ptr<GameInput> (*s_input)(){};

void Changed(Actor* apActor, FollowerWrite aWrite)
{
    const auto input = ActionInput();
    if (!input || !apActor)
        return;
    const auto written = Native::Companions::Write(*apActor, aWrite);
    const auto* line = Native::ActiveLine();
    const auto* script = Native::ActiveScript();
    const FollowerOrderSource source{line ? &line->line : nullptr, script ? &script->line : nullptr,
                                     script ? script->world : WorldId{}};
    const auto event = AttributeOrder(written, source);
    input->followerEvents.Post(event);
}

void Target(PackageTarget* apTarget, uint32_t* apHandle, PackageContext* apContext)
{
    if (const auto input = ActionInput())
        if (const auto start = s_party->Resolve(apTarget, apHandle, apContext))
            input->followerEvents.Post(*start);
}
} // namespace

std::optional<bool> PressFollower(TESObjectREFR* apTarget)
{
    if (!s_input || !apTarget || apTarget->formType != Actor::Type)
        return {};
    const auto input = s_input();
    if (!input)
        return {};
    auto* actor = static_cast<Actor*>(apTarget);
    const bool control = input->CanControl();
    const auto* local = control ? PlayerCharacter::Get() : nullptr;
    const FollowerInput facts{control, local != nullptr, actor == local, local && local->actorState.IsSneaking(),
                              local && s_dialogue->OtherPlayer(actor)};
    const auto step = DecideFollowerPress(facts);
    if (step == FollowerPressStep::Block)
        return false;
    if (step == FollowerPressStep::Native)
        return {};
    const auto seen = Native::Companions::Interaction(*actor);
    if (DecideFollowerPress(facts, &seen) == FollowerPressStep::Native)
        return {};
    const auto [player, target] = s_dialogue->Interaction(actor);
    if (DecideFollowerPress(facts, &seen, target) != FollowerPressStep::Send)
        return false;
    input->followerPresses.Post({player, target});
    return true;
}

void ConnectFollowers(Native::Companions& aParty, Native::Conversations& aDialogue,
                      std::shared_ptr<GameInput> (*aInput)())
{
    s_party = &aParty;
    s_dialogue = &aDialogue;
    s_input = aInput;
    Hooks::SetFollowerCallbacks({
        .teammate = [](Actor* apActor,
                       bool aSet) { Changed(apActor, aSet ? FollowerWrite::Recruit : FollowerWrite::Dismiss); },
        .value =
            [](ActorValueOwner* apOwner, uint32_t aValue, float aAmount) {
                if (auto* actor = Native::Companions::WaitingOwner(apOwner, aValue))
                    Changed(actor, aAmount == 0.f ? FollowerWrite::Follow : FollowerWrite::Wait);
            },
        .target = &Target,
        .sneak = [](Actor* apActor,
                    bool aPlayer) { return ActionInput() ? s_party->Sneaking(*apActor, aPlayer) : aPlayer; },
        .blockInventory =
            [](TESObjectREFR* apRef) {
                const bool actor = apRef && apRef->formType == Actor::Type;
                return BlockFollowerInventory(actor, actor && s_dialogue->OtherPlayer(static_cast<Actor*>(apRef)));
            },
    });
}
} // namespace Coop::Runtime
