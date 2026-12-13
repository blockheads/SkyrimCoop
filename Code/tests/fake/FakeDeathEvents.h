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
        if (aCopy)
        {
            const auto step = MaintainCopyLife({.dead = true, .dying = true, .lying = true, .paired = aPaired});
            if (step == CopyLifeAction::None)
                return;
            if (step == CopyLifeAction::FinishDeath)
                ++terminal;
        }
        else
            ++terminal;
        pending = false;
    }
};
} // namespace Coop::Tests
