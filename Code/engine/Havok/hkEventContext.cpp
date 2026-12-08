#include <Havok/hkEventContext.h>

// NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init): padding
hkEventContext::hkEventContext(hkbCharacter* apCharacter, ahkpWorld* apWorld)
    : character(apCharacter)
    , hkpWorld(apWorld)
{
}
