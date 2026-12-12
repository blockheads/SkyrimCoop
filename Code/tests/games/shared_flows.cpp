#include "Fixtures.h"

SCENARIO_METHOD(PartyOfTwo<>, "A player's slowed clock slows everyone's", "[shared]")
{
    // A kill cam on the guest's game.
    party.As(party.Guest(), [&] { guest.SlowsTime(0.25f); });
    party.Until([&] { return host.TimeMultiplier() == 0.25f; }, "the host's clock runs at the kill cam's speed");
    CHECK(guest.TimeMultiplier() == 0.25f);

    party.As(party.Guest(), [&] { guest.SlowsTime(1.f); });
    party.Until([&] { return host.TimeMultiplier() == 1.f && guest.TimeMultiplier() == 1.f; },
                "both run at full speed when it ends");
}

// clock-slows-for-everyone: the host slowing reaches the guest too; two slowing at once, the slowest holds both until it ends.
SCENARIO_METHOD(PartyOfTwo<>, "The host's slowed clock slows everyone's; two at once, the slowest holds", "[shared]")
{
    const auto cBothAt = [&](float aSpeed) { return host.TimeMultiplier() == aSpeed && guest.TimeMultiplier() == aSpeed; };

    party.As(party.Host(), [&] { host.SlowsTime(0.5f); });
    party.Until([&] { return cBothAt(0.5f); }, "the host's slowed: both run at half speed");
    party.As(party.Host(), [&] { host.SlowsTime(1.f); });
    party.Until([&] { return cBothAt(1.f); }, "the host's back: both at full speed");

    party.As(party.Host(), [&] { host.SlowsTime(0.5f); });
    party.Until([&] { return cBothAt(0.5f); }, "the host slows");
    party.As(party.Guest(), [&] { guest.SlowsTime(0.25f); });
    party.Until([&] { return cBothAt(0.25f); }, "the guest's slower than the host's: both at its speed");
    party.As(party.Guest(), [&] { guest.SlowsTime(1.f); });
    party.Until([&] { return cBothAt(0.5f); }, "the guest's ends: the host's still holds both");
    party.As(party.Host(), [&] { host.SlowsTime(1.f); });
    party.Until([&] { return cBothAt(1.f); }, "both back to full speed");
}
