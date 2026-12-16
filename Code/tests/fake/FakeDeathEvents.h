#pragma once
#include <copy/rules/Representation.h>

namespace Coop::Tests
{
// IsDead is true during both phases. Only native completion dispatches the second event.
// These games check which step we select. The native-pairs listener checks the actual events.
struct FakeDeathEvents
{
    unsigned dying{}, terminal{};
    bool pending{};

    void Begin()
    {
        ++dying;
        pending = true;
    }

    void Rest(bool aCopy, bool aPaired)
    {
        if (!pending)
            return;
        const CopyVitality body{.dead = true, .dying = true, .lying = true, .paired = aPaired};
        if (aCopy && MaintainCopyLife(body) != CopyLifeAction::FinishQuietDeath)
            return;
        ++terminal;
        pending = false;
    }
};
} // namespace Coop::Tests
