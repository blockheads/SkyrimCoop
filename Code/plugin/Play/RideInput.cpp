#include <Intercepts/Mounts.h>
#include <Play/Inputs.h>
#include <adapters/Mounts/Riding.h>
#include <game/GameInput.h>
#include <mounts/RideInputs.h>

namespace Coop::Runtime
{
namespace
{
std::shared_ptr<GameInput> (*s_input)(){};

std::shared_ptr<RideInputs> Rides(bool aPress = false)
{
    const auto input = s_input();
    return input ? input->RideCallbacks(aPress) : nullptr;
}
} // namespace

void ConnectMounts(Native::Riding& aRiding, std::shared_ptr<GameInput> (*apInput)())
{
    s_input = apInput;
    aRiding.Install({.begin =
                         [](WorldId aWorld, ActorLife aRider, ActorLife aHorse) {
                             const auto rides = Rides(true);
                             return rides ? rides->Begin(aWorld, aRider, aHorse) : std::nullopt;
                         },
                     .started =
                         [](WorldId aWorld, const RidePress& aPress, bool aStarted, std::optional<Interaction> aLink) {
                             if (const auto rides = Rides())
                                 rides->Started(aWorld, aPress, aStarted, aLink);
                         },
                     .board =
                         [](WorldId aWorld, ActorLife aHorse, ActorLife aDriver, bool aActivate) {
                             const auto rides = Rides(true);
                             return rides && rides->Board(aWorld, aHorse, aDriver, aActivate);
                         },
                     .detached =
                         [](const Interaction& aLink) {
                             if (const auto rides = Rides())
                                 rides->Detached({aLink});
                         },
                     .driving =
                         [](WorldId aWorld, ActorLife aHorse) {
                             const auto rides = Rides();
                             return rides && rides->Driving(aWorld) == aHorse;
                         }});
    static constexpr Hooks::MountCallbacks callbacks{.start = &Native::Riding::Initiate,
                                                     .prompt = &Native::Riding::Prompt,
                                                     .activate = &Native::Riding::Activate,
                                                     .attached = &Native::Riding::Attached,
                                                     .detach = &Native::Riding::Detach,
                                                     .seat = &Native::Riding::SeatRider,
                                                     .result = &Native::Riding::SeatResult,
                                                     .controller = &Native::Riding::Controller,
                                                     .graphs = &Native::Riding::Graphs,
                                                     .read = &Native::Riding::Read,
                                                     .done = &Native::Riding::Done};
    Hooks::SetMountCallbacks(&callbacks);
}
} // namespace Coop::Runtime
