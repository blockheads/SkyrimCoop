#include <BSCore/LockOrder.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <Intercepts/Actors.h>

namespace Hooks
{
namespace
{
SuppressDecision s_suppress;
UpdateCopy s_update;
UpdateCopy s_package;
MoveCopy s_move;

struct UpdateAI : Detour<37347>
{
    static void Hook(Actor* apActor, float aDelta)
    {
        if (!s_update || !s_update(apActor))
            Real(apActor, aDelta);
    }
};

struct ApplyMovement : Detour<37356>
{
    static void Hook(Actor* apActor, float aDelta)
    {
        if (!s_move || !s_move(apActor, aDelta))
            Real(apActor, aDelta);
    }
};

struct StartCombat : Detour<38561>
{
    static bool Hook(Actor* apActor, Actor* apTarget, void* apGroup)
    {
        if (s_suppress && s_suppress(apActor))
            return false;
        return Real(apActor, apTarget, apGroup);
    }
};

struct CheckForNewPackage : Detour<39114>
{
    static bool Hook(void* apProcess, Actor* apActor, uint64_t aFlags)
    {
        if (s_package && s_package(apActor))
            return false;
        return Real(apProcess, apActor, aFlags);
    }
};

struct DoDamage : Detour<37335>
{
    static bool Hook(Actor* apActor, float aDamage, Actor* apHitter, bool aNoDifficulty)
    {
        if (s_suppress && s_suppress(apActor))
            return false;
        return Real(apActor, aDamage, apHitter, aNoDifficulty);
    }
};

Initializer s_actors([] {
    Install<UpdateAI>();
    Install<ApplyMovement>();
    Install<StartCombat>();
    Install<CheckForNewPackage>();
    Install<DoDamage>();
    // Skyrim runs these jobs for every actor. Their Real calls are engine work.
    // Work we initiate still has a separate callback and native adapter frame.
    LockOrder::IgnoreFrames(EntryOf<UpdateAI>());
    LockOrder::IgnoreFrames(EntryOf<ApplyMovement>());
    LockOrder::IgnoreFrames(EntryOf<CheckForNewPackage>());
});
} // namespace

void SetActorCallbacks(SuppressDecision aSuppressDecision, UpdateCopy aUpdate, UpdateCopy aPackage, MoveCopy aMove)
{
    s_suppress = aSuppressDecision;
    s_update = aUpdate;
    s_package = aPackage;
    s_move = aMove;
}
} // namespace Hooks
