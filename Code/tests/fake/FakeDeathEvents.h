#pragma once
#include <copy/rules/Representation.h>

namespace Coop::Tests
{
// IsDead is true during both phases. Only native completion dispatches the second event.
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
        if (aCopy && MaintainCopyLife(body) != CopyLifeAction::FinishDeath)
            return;
        ++terminal;
        pending = false;
    }
};
} // namespace Coop::Tests
