#include <party/rules/Stacks.h>
#include <inventory/rules/Drops.h>
#include <inventory/rules/Pickup.h>

namespace Coop
{
namespace
{
StackKey OffBody(StackKey aStack)
{
    aStack.worn = false;
    aStack.wornLeft = false;
    return aStack;
}
} // namespace

DropPlacement PlanDropPlacement(const LooseItem& aItem, bool aOriginal)
{
    if (!aItem.drop || !aItem.drop->site.WellFormed() || !ValidDrop({aItem.item, aItem.count}))
        return DropPlacement::Invalid;
    if (aOriginal)
        return DropPlacement::Original;
    if (aItem.drop->image)
        return DropPlacement::Image;
    return aItem.item.HasBinding() ? DropPlacement::MoveBinding : DropPlacement::Spawn;
}

DropWithdrawal WithdrawDrop(const Quantity& aStack)
{
    return aStack.item.HasBinding() ? DropWithdrawal::Recover : DropWithdrawal::Discard;
}

bool MatchesDrop(const Amount& aLoss, const Quantity& aStack)
{
    return ValidDrop(aStack) && aLoss.delta <= -aStack.count && OffBody(aLoss.item) == aStack.item;
}

std::optional<Quantity> ApproveDrop(const Taker* apPlayer, const Report& aReport, int32_t aAccepted)
{
    if (!Eligible(apPlayer, aReport.actor) || aReport.trainer || !aReport.drop || !aReport.drop->WellFormed() ||
        aAccepted >= 0 || aAccepted < -INT16_MAX || aAccepted != aReport.amount.delta)
        return {};
    Quantity stack{OffBody(aReport.amount.item), -aAccepted};
    if (!MatchesDrop(aReport.amount, stack))
        return {};
    return stack;
}

SubjectId DropId(ActionId aAction)
{
    // Placed ids have no high word. Alias ids have a plugin quest in that word, never FF.
    return SubjectId{0xff00000000000000ULL | static_cast<uint64_t>(aAction)};
}

Pose SavedDropPose(Pose aPose)
{
    if (!aPose.tick)
        return {aPose.object};
    aPose.action = {};
    aPose.tick = 1;
    return aPose;
}

std::optional<LooseItem> ItemForSave(const LooseItem& aItem, InventoryImage aImage, uint32_t aForm)
{
    if (!aItem.drop)
        return aImage == InventoryImage::Ordinary ? std::nullopt : std::optional{aItem};
    if (!aItem.present)
        return {};

    auto saved = aItem;
    auto& drop = *saved.drop;
    drop.player = {};
    drop.change = {};
    // A form made since the load is absent from the old ESS. Keep its original image number (possibly zero).
    if (aImage != InventoryImage::Loaded && aForm)
        drop.image = aForm;
    if (aImage == InventoryImage::Ordinary)
    {
        saved.grip.reset();
        // Skyrim saves the native body's position. Only an unplaced drop needs the last hand sample.
        saved.pose = drop.image ? Pose{saved.object} : SavedDropPose(saved.pose);
    }
    return saved;
}

bool UnplacedPose(const LooseItem& aItem, bool aImage)
{
    return aItem.pose.tick && aItem.present && aItem.drop && !aItem.drop->image && !aImage;
}

DropInspection InspectDropSource(const LooseItem* apKnown, bool aImage)
{
    if (apKnown && apKnown->drop && !aImage)
        return apKnown->drop->image ? DropInspection::Wait : DropInspection::Record;
    return DropInspection::Native;
}

bool ChangesLoadedDrop(const LooseItem& aItem)
{
    return aItem.drop && aItem.drop->image;
}

bool TrackDrop(const std::optional<GroundStack>& aGround)
{
    return aGround && aGround->site.WellFormed() && ValidDrop(aGround->stack);
}

bool CanSpawnDrop(const GroundStack& aStack)
{
    return aStack.site.WellFormed() && aStack.stack.item.WellFormed() && aStack.stack.count > 0 &&
           aStack.stack.count <= INT16_MAX;
}

RefusedDrop RejectDrop(const Report& aReport, int32_t aAccepted)
{
    RefusedDrop result;
    if (aAccepted < 0 && !aReport.amount.item.HasBinding())
        result.refund = Amount{aReport.amount.item, -aAccepted};
    result.reply = {{}, Reason::Insufficient, 0, {}, aReport.change};
    return result;
}

bool InstallHostDrop(const LooseItem& aItem, PlayerId aHost, const Taker* apPlayer, int32_t aCount)
{
    return aItem.drop &&
           (!aItem.item.HasBinding() || aItem.drop->player == aHost || (apPlayer && aCount == aItem.count));
}

DropPublication PublishDrop(const LooseItem& aItem, PlayerId aHost, DropRead aPlaced)
{
    if (!aItem.drop)
        return {};
    const auto& origin = *aItem.drop;
    const bool bound = aItem.item.HasBinding();
    if (bound && aPlaced.state == DropState::Unloaded)
        return {.wait = true};
    if (aPlaced.state == DropState::Failed)
    {
        if (origin.player != PlayerId{})
            return {.refusal = Unavailable{{}, Reason::TransferFailed, 0, {}, origin.change}};
        return {};
    }
    return {.publish = true,
            .debitHost = bound && origin.player != aHost,
            .invalidate = bound,
            .remember = aPlaced.state == DropState::Bound};
}

DropOrigin StoredDrop(DropOrigin aOrigin)
{
    // Only the first notice can match the dropper's original.
    aOrigin.player = {};
    aOrigin.change = {};
    return aOrigin;
}

DropInstall PlanLanding(const LooseItem& aItem, PlayerId aHere, bool aPort,
                        const std::map<NativeDrop, GroundStack>& aDropped,
                        const std::map<uint64_t, OriginalDrop>& aOriginals)
{
    const Quantity stack{aItem.item, aItem.count};
    if (!aPort || !aItem.drop || !ValidDrop(stack))
        return {DropLanding::Invalid};
    const auto& origin = *aItem.drop;
    if (origin.player == aHere)
    {
        const auto own = aOriginals.find(origin.change);
        if (own == aOriginals.end() || own->second.ground.stack != stack || own->second.ground.site != origin.site)
            return {DropLanding::Invalid};
        return {DropLanding::Reuse, origin.change};
    }
    if (aItem.item.HasBinding() && !origin.image)
    {
        // The party's one list can already be on this floor awaiting a debit or refusal.
        const auto alias = aItem.item.alias;
        for (const auto& [ref, ground] : aDropped)
            if (ground.stack.item.alias == alias)
                return {DropLanding::Wait};
        for (const auto& [change, own] : aOriginals)
            if (own.ground.stack.item.alias == alias)
            {
                if (!own.failure || own.ground.stack != stack)
                    return {DropLanding::Wait};
                return {own.ground.site == origin.site ? DropLanding::Reuse : DropLanding::Recover, change};
            }
    }
    return {DropLanding::Place};
}

bool SkipLanding(const LooseItem& aItem, PlayerId aHere, bool aPresent, bool aInstalled)
{
    return !aItem.drop || aInstalled || (!aPresent && !aItem.drop->image && aItem.drop->player != aHere);
}

LandingResult AfterLanding(const LooseItem& aItem, DropState aState, Placement aPlacement)
{
    if (!aItem.drop || aState != DropState::Bound)
        return {.retry = aState == DropState::Unloaded};
    return {.wake = true,
            .refresh = aItem.item.HasBinding() && !aItem.drop->image,
            .placement = aPlacement == Placement::Unloaded ? Placement::Pending : aPlacement};
}

DropCleanup ResolveOriginal(const OriginalDrop& aOriginal)
{
    if (!aOriginal.failure)
        return DropCleanup::Keep;
    if (aOriginal.ground.stack.item.HasBinding())
        return DropCleanup::Recover;
    return *aOriginal.failure == Reason::Insufficient ? DropCleanup::Withdraw : DropCleanup::Release;
}
} // namespace Coop
