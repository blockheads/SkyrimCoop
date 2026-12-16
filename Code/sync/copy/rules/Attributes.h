#pragma once
#include <copy/CopyTypes.h>

namespace Coop
{
[[nodiscard]] const AttributeMask& SharedValues(bool aPlayer);
[[nodiscard]] bool AcceptValues(PlayerId aSender, const ActorRole* apRole, const AttributeChanges& aChange);
void MergeValues(Attributes& aHeld, const Attributes& aChanges);
} // namespace Coop
