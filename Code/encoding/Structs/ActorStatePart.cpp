#include <Structs/ActorStatePart.h>

#include <cmath>

bool ActorStatePart::SameState(const ActorStatePart& acRhs) const noexcept
{
    return Flags1 == acRhs.Flags1 && Flags2 == acRhs.Flags2 && InKillMove == acRhs.InKillMove && Killer == acRhs.Killer && HandsUp == acRhs.HandsUp &&
           Noise == acRhs.Noise && std::fabs(Alpha - acRhs.Alpha) <= 1e-4f;
}

