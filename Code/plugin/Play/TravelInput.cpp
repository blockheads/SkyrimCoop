#include <Intercepts/Travel.h>
#include <Play/Inputs.h>
#include <adapters/Time/TravelClock.h>
#include <adapters/Travel/PlayerTravel.h>
#include <game/GameInput.h>
#include <memory>
#include <new>
#include <travel/TravelGate.h>
#include <utility>

namespace Coop::Runtime
{
namespace
{
struct ActiveTravel
{
    ActiveTravel(std::shared_ptr<GameInput> aInput, std::shared_ptr<TravelGate> aGate, TravelGate::Pass aPass)
        : input(std::move(aInput)), gate(std::move(aGate)), pass(aPass)
    {
    }
    std::shared_ptr<GameInput> input;
    std::shared_ptr<TravelGate> gate;
    TravelGate::Pass pass;
    Native::TravelClock clock;
};

static_assert(sizeof(ActiveTravel) <= sizeof(Hooks::TravelScope) &&
              alignof(ActiveTravel) <= alignof(Hooks::TravelScope));

void TravelPermission(bool aQuery, bool aAllowed)
{
    if (aQuery || aAllowed)
        return;
    if (const auto input = ActionInput())
        if (const auto gate = input->travel.load())
            gate->MapRefused();
}

Hooks::TravelStep BeforeTravel(PlayerCharacter* apPlayer, Hooks::TravelScope& aScope)
{
    const auto input = ActionInput();
    const auto gate = input ? input->travel.load() : nullptr;
    if (!gate)
        return Hooks::TravelStep::Run;

    TravelGate::Pass pass{TravelGate::Step::Run};
    if (const auto queued = Native::QueuedTravel(*apPlayer))
    {
        pass = gate->Before(*queued);
        if (pass.step == TravelGate::Step::Cancel)
            Native::CancelTravel(*apPlayer);
        if (pass.step != TravelGate::Step::Run)
            return Hooks::TravelStep::Skip;
    }
    // 40438 also builds moves internally (jail). Its return is set only after a native move.
    new (aScope.bytes) ActiveTravel(input, gate, pass);
    return Hooks::TravelStep::Track;
}

void AfterTravel(uintptr_t aMoved, Hooks::TravelScope& aScope)
{
    auto* active = std::launder(reinterpret_cast<ActiveTravel*>(aScope.bytes));
    const auto input = std::move(active->input);
    const auto gate = std::move(active->gate);
    auto pass = active->pass;
    pass.hours = active->clock.Hours();
    active->~ActiveTravel();
    if (aMoved && input->CanAct())
        gate->Moved(pass);
}
} // namespace

void ConnectTravel()
{
    Hooks::SetTravelCallbacks({.before = &BeforeTravel, .after = &AfterTravel, .permission = &TravelPermission});
}
} // namespace Coop::Runtime
