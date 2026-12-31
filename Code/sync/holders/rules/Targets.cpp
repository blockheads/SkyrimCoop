#include <holders/rules/Transfer.h>

namespace Coop
{
namespace
{
std::optional<HolderTarget> Placed(HolderId aId)
{
    if (!aId.Placed() || aId.object == SubjectId{} || aId.object == SubjectId{kPlayerRef} ||
        aId.object >= SubjectId{0xff000000})
        return {};
    return HolderTarget{aId, static_cast<uint32_t>(aId.object)};
}

std::optional<HolderTarget> SourceTarget(ActorLife aBody, std::span<const ActorSource> aSources)
{
    for (const auto& source : aSources)
        if (source.body == aBody && source.form && source.form != kPlayerRef && source.handle)
            return HolderTarget{{aBody.actor, aBody.life}, source.form, source.handle};
    return {};
}
} // namespace

std::optional<HolderTarget> CreatedTarget(ObjectId aId, std::optional<ObjectAddress> aHere)
{
    if (!aHere || aHere->form < 0xff000000 || !aHere->handle || aId.form < 0xff000000 || aId.birth == ActionId{})
        return {};
    return HolderTarget{{SubjectId{aId.form}, {}, aId.birth}, aHere->form, aHere->handle};
}

std::optional<HolderTarget> HostTarget(HolderId aId, const ActorRole* apRole, std::span<const ActorSource> aSources)
{
    if (!apRole)
        return Placed(aId);
    if (aId.birth != ActionId{} || apRole->player || aId.life == LifeId{} || apRole->body != ActorLife{aId.object, aId.life})
        return {};
    return SourceTarget(apRole->body, aSources);
}

std::optional<HolderTarget> LocalTarget(HolderId aId, const CopyView& aView)
{
    const auto it = aView.actors.find(aId.object);
    if (it == aView.actors.end())
        return Placed(aId);
    const auto& actor = it->second;
    const auto& key = actor.binding;
    if (actor.record.player || !actor.ready || !key || !key->form || key->form == kPlayerRef || !key->registration ||
        key->world != aView.world || key->body != ActorLife{aId.object, aId.life} ||
        key->body != actor.record.actor.body)
        return {};
    return HolderTarget{aId, key->form, 0, key};
}

ContentsTarget TakesContents(HolderId aId, const CopyView& aView, const std::optional<HolderTarget>& aShopChest,
                             const std::optional<HolderTarget>& aOpen, const std::optional<HolderTarget>& aTook,
                             bool aRolled)
{
    if (!aId.Placed())
        return {LocalTarget(aId, aView)};
    if (aShopChest && aShopChest->id == aId)
        return {aShopChest};
    if (aOpen && aOpen->id == aId)
        return {aOpen};
    // A purged cell deletes its references. The chest a player pressed on can have a new handle since.
    if (aRolled)
        return {LocalTarget(aId, aView)};
    if (aTook && aTook->id == aId)
        return {aTook, true};
    return {};
}

std::optional<HolderTarget> GiftTarget(const GiftOffer& aOffer, const CopyView& aView,
                                       std::span<const ActorSource> aSources)
{
    if (aView.local != aOffer.picker || !aView.LivingNpc(aOffer.provider))
        return {};
    if (aView.here == aView.host)
        return SourceTarget(aOffer.provider, aSources);
    return LocalTarget({aOffer.provider.actor, aOffer.provider.life}, aView);
}

std::optional<HolderTarget> ResolveMenuHolder(HolderMenu aMenu, const CopyView& aView,
                                              std::span<const ActorSource> aSources)
{
    if (!aMenu.handle || !aMenu.form || aMenu.form == kPlayerRef)
        return {};
    if (!aMenu.actor)
    {
        auto result = Placed({SubjectId{aMenu.form}});
        if (result)
            result->handle = aMenu.handle;
        return result;
    }
    if (aView.here == aView.host)
    {
        for (const auto& source : aSources)
            if (source.form == aMenu.form && source.handle == aMenu.handle)
                return HolderTarget{{source.body.actor, source.body.life}, aMenu.form, aMenu.handle};
        return {};
    }
    for (const auto& [id, actor] : aView.actors)
        if (actor.binding && actor.binding->form == aMenu.form)
        {
            auto result = LocalTarget({id, actor.record.actor.body.life}, aView);
            if (result)
                result->handle = aMenu.handle;
            return result;
        }
    return {};
}

bool ShowContents(HolderId aId, const std::optional<HolderTarget>& aOpen, const CopyView& aView,
                  const std::optional<HolderTarget>& aTook)
{
    if (aId.birth != ActionId{})
        return aId.life == LifeId{} && aId.object >= SubjectId{0xff000000} && aId.object <= SubjectId{UINT32_MAX};
    if (aId.life == LifeId{})
        return (aOpen && aOpen->id == aId) || (aTook && aTook->id == aId);
    // A body may still be waiting for its model. Its life must already be known.
    const auto row = aView.actors.find(aId.object);
    return row != aView.actors.end() && !row->second.record.player &&
           row->second.record.actor.body == ActorLife{aId.object, aId.life};
}

bool FromHolderMenu(const Unavailable& aRefusal, const std::optional<HolderTarget>& aOpen)
{
    // A repeated press can be refused after Take All has already closed the menu.
    if (aRefusal.reason == Reason::StaleOffer)
        return aRefusal.press != 0;
    return aOpen && aRefusal.object == aOpen->id.object && !aRefusal.press;
}

std::string_view BarterRefusal(Reason aReason)
{
    switch (aReason)
    {
    case Reason::Equipped:
        return "Unequip this item before selling it.";
    case Reason::StaleOffer:
        return "The merchant's stock changed. Choose again.";
    case Reason::Insufficient:
        return "You no longer have enough gold or items.";
    default:
        return "The trade could not be completed.";
    }
}

std::string_view HolderRefusal(Reason aReason)
{
    switch (aReason)
    {
    case Reason::StaleOffer:
        return "That selection was already submitted.";
    case Reason::Gone:
        return "The container changed or closed. Open it again.";
    case Reason::Insufficient:
        return "That stack is no longer available.";
    case Reason::Ineligible:
        return "You cannot move items right now.";
    default:
        return "This item cannot be moved.";
    }
}

bool SameMenu(const HolderTarget& aTarget, const std::optional<HolderTarget>& aOpen)
{
    if (!aOpen || aTarget.id != aOpen->id || aTarget.handle != aOpen->handle || aTarget.form != aOpen->form)
        return false;
    return aTarget.copy ? aOpen->copy && aTarget.copy->registration == aOpen->copy->registration : !aOpen->copy;
}

bool IsGift(HolderAction aAction)
{
    return aAction.gift && aAction.reason == HolderReason::Container;
}

std::optional<HolderTarget> RequestedTarget(const HolderRequest& aRequest, const OpenHolder* apOpen,
                                            const ActorRole* apRole, std::span<const ActorSource> aSources,
                                            const HolderTarget* apCreated)
{
    auto target = HostTarget(aRequest.holder, apRole, aSources);
    if (aRequest.holder.birth != ActionId{} && apCreated && !apRole && apCreated->id == aRequest.holder)
        target = *apCreated;
    if (!target || !aRequest.move)
        return target;
    // GiftMenu supplies both actor handles to the move. There is no ContainerMenu registration.
    if (IsGift(aRequest.move->action))
        return apRole && apRole->alive ? target : std::nullopt;
    if (!apOpen || apOpen->actor != aRequest.actor || apOpen->id != aRequest.holder ||
        (target->handle && target->handle != apOpen->handle))
        return {};
    target->handle = apOpen->handle;
    return target;
}
} // namespace Coop
