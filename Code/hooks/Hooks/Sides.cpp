#include <ActorTokens.h>

#include <Actor.h>
#include <ActorExtension.h>

std::optional<ActorSide> SideOf(Actor* apActor) noexcept
{
    const auto* pExtension = apActor ? ExtensionOf(*apActor) : nullptr;
    if (!pExtension)
        return std::nullopt;
    if (pExtension->IsCopy())
        return CopyRef(apActor);
    return OwnedRef(apActor);
}

std::optional<ActorSide> SideOfReference(TESObjectREFR* apReference) noexcept
{
    // A form type test, not an RTTI cast: some of these hooks run for every reference each frame (20123).
    return apReference && apReference->formType == Actor::Type ? SideOf(static_cast<Actor*>(apReference)) : std::nullopt;
}
