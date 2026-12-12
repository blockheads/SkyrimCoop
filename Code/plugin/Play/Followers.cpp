#include <Actor.h>
#include <Intercepts/Followers.h>
#include <Play/Followers.h>
#include <Play/Inputs.h>
#include <adapters/Dialogue/Conversations.h>
#include <adapters/Followers/Companions.h>
#if __has_include(<adapters/Scripts/Dispatch.h>)
#include <adapters/Scripts/Dispatch.h>
#endif
#include <followers/rules/Orders.h>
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
    auto event = Native::Companions::Write(*apActor, aWrite);
    if (const auto* line = Native::ActiveLine())
        event.cause = line->line;
#if __has_include(<adapters/Scripts/Dispatch.h>)
    // The VM normally runs the end fragment after 25616 has returned.
    else if (const auto* script = Native::ActiveScript())
    {
        event.world = script->world;
        event.cause = script->line;
    }
#endif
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
    if (!RequestActivation(Native::Companions::Base(*actor), actor->IsDead(),
                           (actor->flags1 & Actor::kPlayerTeammate) != 0))
        return {};
    if (!input->CanControl())
        return false;
    const auto [player, target] = s_dialogue->Interaction(actor);
    if (target == ActorLife{})
        return false;
    // Copies do not own teammate flags or aliases. A member's next press is ordinary dialogue.
    if (const auto members = input->followers.load())
        if (const auto it = members->find(target.actor); it != members->end() && it->second.body == target)
            return {};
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
        .teammate = [](Actor* apActor, bool aSet) {
            Changed(apActor, aSet ? FollowerWrite::Recruit : FollowerWrite::Dismiss);
        },
        .value = [](ActorValueOwner* apOwner, uint32_t aValue, float aAmount) {
            if (auto* actor = Native::Companions::WaitingOwner(apOwner, aValue))
                Changed(actor, aAmount == 0.f ? FollowerWrite::Follow : FollowerWrite::Wait);
        },
        .target = &Target,
        .sneak = [](Actor* apActor, bool aPlayer) {
            return ActionInput() ? s_party->Sneaking(*apActor, aPlayer) : aPlayer;
        },
        .otherPlayer = [](TESObjectREFR* apRef) {
            return apRef && apRef->formType == Actor::Type && s_dialogue->OtherPlayer(static_cast<Actor*>(apRef));
        },
    });
}
} // namespace Coop::Runtime
