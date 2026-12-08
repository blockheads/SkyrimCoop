#include <AnimationCalls.h>
#include <animation/ActorStateRules.h>
#include <References.h>
#include <PlayerCharacter.h>
#include <ActorExtension.h>

bool AnimationCalls::LoadAnimationGraphState(const TESObjectREFR& acReference, const std::string& acState) noexcept
{
    auto* pActor = Cast<Actor>(const_cast<TESObjectREFR*>(&acReference));
    uint32_t flags[2]{};
    if (!pActor || acState.size() < sizeof(flags))
        return false;
    std::memcpy(flags, acState.data(), sizeof(flags));
    const uint32_t cPreviousFlags1 = pActor->actorState.flags1;
    const uint32_t cPreviousFlags2 = pActor->actorState.flags2;
    const bool cLoaded = acReference.LoadGraphs(acState.substr(sizeof(flags)));
    if (cLoaded)
    {
        // A copy's part bits are its record's (ActorStateService), which can be newer than this state.
        pActor->actorState.flags1 = ExtensionOf(*pActor)->IsCopy() ? ActorStateRules::Take(flags[0], cPreviousFlags1, ~ActorStateRules::kPartBits1) : flags[0];
        // Weapon choice has its live owner messages; a graph snapshot's transition is historical.
        pActor->actorState.flags2 = ExtensionOf(*pActor)->IsCopy() ? ActorStateRules::FromSnapshot2(flags[1], cPreviousFlags2) : flags[1];
    }
    return cLoaded;
}

bool AnimationCalls::LoadGraphStateFlags(const TESObjectREFR& acReference, const std::string& acState) noexcept
{
    auto* pActor = Cast<Actor>(const_cast<TESObjectREFR*>(&acReference));
    uint32_t flags[2]{};
    if (!pActor || acState.size() < sizeof(flags))
        return false;
    std::memcpy(flags, acState.data(), sizeof(flags));
    pActor->actorState.flags1 = ActorStateRules::FromSnapshot1(flags[0], pActor->actorState.flags1);
    pActor->actorState.flags2 = ActorStateRules::FromSnapshot2(flags[1], pActor->actorState.flags2);
    return true;
}
