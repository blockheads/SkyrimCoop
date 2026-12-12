#pragma once
#include <Functions/Actor.h>
#include <Functions/Forms.h>
#include <Functions/Magic.h>
#include <Functions/References.h>
#include <optional>

namespace Hooks
{
struct MagicCallbacks
{
    void (*freeCast)(ActorMagicCaster*);
    bool (*start)(ActorMagicCaster*, MagicItem*);
    void (*interrupt)(ActorMagicCaster*);
    bool (*guest)();
    bool (*add)(MagicTarget*, MagicTarget::AddTargetData&, Engine::SignatureOf<34526>*);
    void (*adjust)(ActiveEffect*, Actor*, MagicTarget*);
    bool (*perk)(Actor*, TESForm*, double*);
    void (*evaluate)(ActiveEffect*, float, bool, Engine::SignatureOf<34062>*);
    bool (*condition)(const TESConditionItem*, ConditionCheckParams&, Engine::SignatureOf<29924>*);
    void (*visual)(ActiveEffect*, bool, bool);
    std::optional<bool> (*has)(MagicTarget*, MagicItem*, EffectSetting*, BGSKeyword*, MagicItem**);
    BSPointerHandle<Projectile>* (*fire)(BSPointerHandle<Projectile>*, Projectile::LaunchData&, bool,
                                         Engine::SignatureOf<44108>*);
    void (*value)(ActiveEffect*, Actor*, float, unsigned, Engine::SignatureOf<35086>*);
};
void SetMagicCallbacks(MagicCallbacks);
} // namespace Hooks
