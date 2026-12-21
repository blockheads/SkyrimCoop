#include <AI/AIProcess.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESPackage.h>
#include <Functions/Actor.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>

namespace Coop::Native
{
namespace
{
std::string CellOf(const TESObjectREFR* apRef)
{
    const auto* cell = apRef ? apRef->parentCell : nullptr;
    return cell ? std::format("{} {:X}", cell->IsInterior() ? "inside" : "outside", cell->formID) : "nowhere";
}
} // namespace

void ActorCopies::Entry::Hold(Actor& aActor)
{
    // Remember only a bit we set. A pre-hidden root belongs to Skyrim.
    auto* root = aActor.GetNiNode();
    waiting = root != nullptr;
    // Force the hidden first pose only. GraphPlayback steps installed inputs with interpolation disabled.
    if (waiting && !(aActor.flags2 & Actor::kForceAnimGraphUpdate))
    {
        aActor.flags2 |= Actor::kForceAnimGraphUpdate;
        forcedPose = true;
    }
    if (root != hiddenRoot)
        hiddenRoot = nullptr;
    if (root && !(root->flags & NiAVObject::kHidden))
    {
        root->flags |= NiAVObject::kHidden;
        hiddenRoot = root;
    }
}

void ActorCopies::Entry::Show(Actor& aActor)
{
    // Identity only, never dereference a saved node. A free and same-address reuse
    // without an intervening detach observation could clear a replacement node's hide bit.
    if (auto* root = aActor.GetNiNode(); root && root == hiddenRoot)
        root->flags &= ~NiAVObject::kHidden;
    hiddenRoot = nullptr;
    waiting = false;
    if (forcedPose)
    {
        aActor.flags2 &= ~Actor::kForceAnimGraphUpdate;
        forcedPose = false;
    }
}

void ActorCopies::Entry::Release()
{
    const auto ref = Resolve();
    if (auto* actor = ref.Get())
    {
        Show(*actor);
        HoldBleedout(*actor, false, false, 0);
        if (kind == CopyKind::Placed && actor->currentProcess)
        {
            // 37474 checks for a new package. Withdraw the registration first.
            const auto* running = actor->currentProcess->currentPackage.package;
            if (running && running == body.idle->load() && running->packType == TESPackage::kDoNothing &&
                (running->packFlags & 4))
            {
                ENGINE_FUNCTION(endPackage, 37474);
                endPackage(actor, true);
            }
        }
    }
}

bool ActorCopies::Reveal(const PlaybackActor& aActor, const FirstFrameWait& aWait)
{
    auto* entry = Find(aActor.Key());
    if (!entry || !entry->model)
        return false;
    const auto ref = entry->Resolve();
    auto* actor = ref.Get();
    if (!actor || actor->GetNiNode() != entry->model)
        return false;
    const auto* root = actor->GetNiNode();
    const bool hidden = root && root == entry->hiddenRoot && (root->flags & NiAVObject::kHidden);
    entry->Show(*actor);
    if (aWait.ownerAway)
        spdlog::info("Showing copy {:08X}, which waited {} ms for its owner to arrive from another place",
                     entry->key.form, aWait.ownerAway);
    if (!aWait.reason.empty())
        spdlog::warn("Showing copy {:08X} after 1 s waiting for {} ({} ms after its model, {} ms when last checked, "
                     "{} {}, {}, the player {})",
                     entry->key.form, aWait.reason, aWait.age, aWait.lastAge, hidden ? "hidden" : "visible",
                     entry->kind == CopyKind::Player ? "player" : "NPC", CellOf(actor), CellOf(PlayerCharacter::Get()));
    return true;
}
} // namespace Coop::Native
