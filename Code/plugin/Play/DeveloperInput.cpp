#include <Intercepts/Developer.h>
#include <Play/Inputs.h>
#include <adapters/Tools/Developer.h>
#include <chrono>
#include <random>
#include <tools/KillMoveRolls.h>
#include <tools/rules/Developer.h>
#include <tools/rules/Spawning.h>

namespace Coop::Runtime
{
namespace
{
std::optional<uint8_t> Odds()
{
    const auto chance = Native::Developer::Chance();
    return chance && ActionInput() ? chance : std::nullopt;
}

bool Attack(void* apAttacker, void* apTarget, bool aOriginal)
{
    const auto chance = Odds();
    const auto facts = chance ? Native::Developer::ReadKill(apAttacker, apTarget) : std::nullopt;
    if (const auto answer = Dev::BeforeAttackRoll(aOriginal, chance, facts))
        return *answer;
    // A single idle walk can query many candidates. Reuse its roll without locking a Skyrim job.
    thread_local Dev::KillMoveRolls rolls;
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    const auto ms = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(now).count());
    const auto roll =
        rolls.Roll(reinterpret_cast<uintptr_t>(apAttacker), reinterpret_cast<uintptr_t>(apTarget), ms, [] {
            thread_local std::mt19937 random{std::random_device{}()};
            return std::uniform_int_distribution<uint32_t>(0, 99)(random);
        });
    return Dev::ShouldAttackKill(aOriginal, true, chance, roll);
}

bool LastHostile(bool aOriginal)
{
    return Dev::IsLastHostileActor(aOriginal, Odds());
}
} // namespace

void ConnectDeveloper()
{
    Hooks::SetDeveloperCallbacks({&Attack, &LastHostile});
}
} // namespace Coop::Runtime
