#include <Effects/ActiveEffect.h>

#include <Functions/Magic.h>

void ActiveEffect::Dispel(bool aForce) noexcept
{
    ENGINE_FUNCTION(s_dispel, 34061);
    s_dispel(this, aForce);
}
