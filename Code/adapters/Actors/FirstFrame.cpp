#include <NetImmerse/NiNode.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>

namespace Coop::Native
{
void ActorCopies::Entry::Hold(Actor& aActor)
{
    // Remember only a bit we set. A pre-hidden root belongs to Skyrim.
    auto* root = aActor.GetNiNode();
    waiting = root != nullptr;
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
    if (auto* root = aActor.GetNiNode(); root && root == hiddenRoot)
        root->flags &= ~NiAVObject::kHidden;
    hiddenRoot = nullptr;
    waiting = false;
}

void ActorCopies::Entry::Release()
{
    const auto ref = Resolve();
    if (auto* actor = ref.Get())
    {
        Show(*actor);
        if (forcedPose)
            actor->flags2 &= ~Actor::kForceAnimGraphUpdate;
    }
}

bool ActorCopies::Reveal(const PlaybackActor& aActor)
{
    auto* entry = Find(aActor.Key());
    if (!entry || !entry->model)
        return false;
    const auto ref = entry->Resolve();
    auto* actor = ref.Get();
    if (!actor || actor->GetNiNode() != entry->model)
        return false;
    entry->Show(*actor);
    return true;
}
} // namespace Coop::Native
