#include <Intercepts/Travel.h>
#include <Play/Inputs.h>
#include <adapters/Time/TravelClock.h>
#include <adapters/Travel/PlayerTravel.h>
#include <game/GameInput.h>
#include <spdlog/spdlog.h>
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
        spdlog::debug("Travel move to space {:08X} cell {:08X}: step {}, number {}, following {}", queued->target.space,
                      static_cast<uint64_t>(queued->target.place.cell), static_cast<int>(pass.step), pass.number,
                      pass.following);
        if (pass.step == TravelGate::Step::Cancel)
            Native::CancelTravel(*apPlayer);
        if (pass.step != TravelGate::Step::Run)
            return 0;
    }
    // 40438 also builds moves internally (jail). Its return is set only after a native move.
    const Native::TravelClock clock;
    const auto moved = apReal(apPlayer);
    pass.hours = clock.Hours();
    if (pass.number)
        spdlog::debug("Travel move {} returned: moved {}, input open {}", pass.number, moved != 0, input->CanAct());
    if (moved && input->CanAct())
        gate->Moved(pass);
    return moved;
}
} // namespace

void ConnectTravel()
{
    Hooks::SetTravelCallbacks({.process = &ProcessTravel, .permission = &TravelPermission});
}
} // namespace Coop::Runtime
