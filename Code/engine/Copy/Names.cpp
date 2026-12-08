// A copy shows its owner's name (GetDisplayFullName: an alias's, a script's, a player's), overlaid on the reference,
// never the shared base (docs/re/systems/names.md). Read every frame: a name changes through many writes.
#include <Copy/Rows.h>

#include <Actor.h>
#include <core/EngineNames.h>

namespace
{
std::string ReadName(OwnedRef aOwner)
{
    return aOwner->GetDisplayFullName();
}

Applied ApplyName(CopyRef aCopy, const std::string& acName)
{
    // An empty name (an unnamed base) leaves the copy's own; the same one, compared as the engine's pool does, stays.
    if (!acName.empty() && !SameName(aCopy->GetDisplayFullName(), acName))
        aCopy->extraData.SetCustomName(acName.c_str(), true);
    return Applied::Done;
}

const CopyRow s_names = Follows<RecordKind::kName>(Actors, EveryFrame, &ReadName, &ApplyName);
} // namespace
