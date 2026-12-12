#include <AI/AIProcess.h>
#include <Forms/TESPackage.h>
#include <Functions/Actor.h>
#include <NetImmerse/NiNode.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <limits>

namespace Coop::Native
{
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
        // A native action after our last write owns its own timer.
        if (heldNoise && actor->iActionValue == heldNoise && actor->fTimerOnAction == std::numeric_limits<float>::max())
        {
            actor->iActionValue = 0;
            actor->fTimerOnAction = 0;
        }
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

bool ActorCopies::Reveal(const PlaybackActor& aActor, std::string_view aTimeout)
{
    auto* entry = Find(aActor.Key());
    if (!entry || !entry->model)
        return false;
    const auto ref = entry->Resolve();
    auto* actor = ref.Get();
    if (!actor || actor->GetNiNode() != entry->model)
        return false;
    entry->Show(*actor);
    if (!aTimeout.empty())
        spdlog::warn("Showing copy {:08X} after 1 s waiting for {}", entry->key.form, aTimeout);
    return true;
}
} // namespace Coop::Native
