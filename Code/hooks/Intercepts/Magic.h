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
    bool (*blockSummon)();
    bool (*add)(MagicTarget*, MagicTarget::AddTargetData&, Engine::SignatureOf<34526>*);
    bool (*hitSpell)(Actor*, SpellItem*, Actor*);
    bool (*copyPerks)(const Actor*);
    void (*evaluate)(ActiveEffect*, float, bool, Engine::SignatureOf<34062>*);
    void (*visual)(ActiveEffect*, bool, bool);
    std::optional<bool> (*has)(MagicTarget*, MagicItem*, EffectSetting*, BGSKeyword*, MagicItem**);
    BSPointerHandle<Projectile>* (*fire)(BSPointerHandle<Projectile>*, Projectile::LaunchData&, bool,
                                         Engine::SignatureOf<44108>*);
    void (*skill)(ValueModifierEffect*, float, float);
    void (*value)(ActiveEffect*, Actor*, float, unsigned, Engine::SignatureOf<35086>*);
};
void SetMagicCallbacks(MagicCallbacks);
} // namespace Hooks
