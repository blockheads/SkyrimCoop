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

bool MatchesDrop(const Amount& aLoss, const Quantity& aStack)
{
    return aStack.ValidDrop() && aLoss.delta <= -aStack.count && OffBody(aLoss.item) == aStack.item;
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

uint32_t DropImage(const LooseItem& aItem, uint32_t aBoundForm)
{
    if (!aItem.present || !aItem.drop)
        return 0;
    return aBoundForm ? aBoundForm : aItem.drop->image;
}

bool LeavesWorld(const LooseItem* apKnown, bool aPendingPickup)
{
    return !aPendingPickup && (!apKnown || apKnown->present);
}

bool LeavesWorld(const Deletion& aDeletion, const LooseItem* apKnown, bool aPendingPickup)
{
    return !aDeletion.cellUnloading && LeavesWorld(apKnown, aPendingPickup);
}

bool DropGone(const LooseItem& aItem, bool aRemoved, bool aPendingPickup)
{
    return aItem.drop && aRemoved && LeavesWorld(&aItem, aPendingPickup);
}

bool ReusedDropImage(SubjectId aExisting, const LooseItem& aItem, uint32_t aBoundForm, SubjectId aIncoming,
                     uint32_t aForm)
{
    return aExisting != aIncoming && aForm >= 0xff000000 && DropImage(aItem, aBoundForm) == aForm;
}
} // namespace Coop
