#include <ActorTokens.h>

#include <Actor.h>
#include <ActorExtension.h>

std::optional<ActorSide> SideOf(Actor* apActor) noexcept
{
    const auto* pExtension = apActor ? apActor->GetExtension() : nullptr;
    if (!pExtension)
        return std::nullopt;
    if (pExtension->IsCopy())
        return CopyRef(apActor);
    return OwnedRef(apActor);
}
