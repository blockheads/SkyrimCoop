#include <Intercepts/Travel.h>
#include <Play/Inputs.h>
#include <adapters/Time/TravelClock.h>
#include <adapters/Travel/PlayerTravel.h>
#include <game/GameInput.h>
#include <travel/TravelGate.h>

namespace Coop::Runtime
{
namespace
{
void TravelPermission(bool aQuery, bool aAllowed)
{
    if (aQuery || aAllowed)
        return;
    if (const auto input = ActionInput())
        if (const auto gate = input->travel.load())
            gate->MapRefused();
}

uintptr_t ProcessTravel(PlayerCharacter* apPlayer, Engine::SignatureOf<40438>* apReal)
{
    const auto input = ActionInput();
    const auto gate = input ? input->travel.load() : nullptr;
    if (!gate)
        return apReal(apPlayer);

    TravelGate::Pass pass{TravelGate::Step::Run};
    if (const auto queued = Native::QueuedTravel(*apPlayer))
    {
        pass = gate->Before(*queued);
        if (pass.step == TravelGate::Step::Cancel)
            Native::CancelTravel(*apPlayer);
        if (pass.step != TravelGate::Step::Run)
            return 0;
    }
    // 40438 also builds moves internally (jail). Its return is set only after a native move.
    const Native::TravelClock clock;
    const auto moved = apReal(apPlayer);
    if (moved && input->CanAct())
    {
        pass.hours = clock.Hours();
        gate->Moved(pass);
    }
    return moved;
}
} // namespace

void ConnectTravel()
{
    Hooks::SetTravelCallbacks(&ProcessTravel, &TravelPermission);
}
} // namespace Coop::Runtime
