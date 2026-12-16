#pragma once
#include <magic/MagicTypes.h>

namespace Coop
{
// Reading this game's own actors.
struct AuraScan
{
    std::vector<SubjectId> bodies;
    SubjectId cursor{};
    uint64_t next{};
};
[[nodiscard]] AuraScan ScanAuras(const CopyView& aView, SubjectId aCursor, uint64_t aNext, uint64_t aNow);
[[nodiscard]] bool ReportsAura(const AuraState* apSeen, const AuraState& aState);

// Showing another game's actor.
struct ShownAura
{
    ActorKey binding;
    std::vector<uint32_t> drawn;
    TrainingChanges needed = TrainingChanges::All();
    uint64_t skillRevision{};
    bool installed{};
    uint64_t check{};
};
[[nodiscard]] TrainingChanges MergeTraining(const TrainingChanges& aNeeded, const AuraState* apOld,
                                            const AuraState& aNext);
// No value while the copy cannot take the state, or nothing is due yet.
[[nodiscard]] std::optional<ShownAura> RefreshAura(const ShownAura& aShown, const AuraState& aState,
                                                   const Representation* apCopy, uint64_t aNow);
[[nodiscard]] TrainingChanges TrainingDue(const ShownAura& aShown, const AuraState& aState, bool aTrained);
[[nodiscard]] ShownAura FinishAura(const ShownAura& aShown, const AuraState& aState);

// One event from the host.
enum class MagicStep : uint8_t
{
    Run,
    Wait,
    Drop,
    Expire
};
struct MagicPlan
{
    MagicStep step{};
    uint64_t until{};
};
[[nodiscard]] MagicPlan PlanMagic(const CopyView& aView, const MagicEvent& aEvent, uint64_t aUntil,
                                  const AuraState* apCaster, const ShownAura* apShown, uint64_t aNow);
[[nodiscard]] bool RetriesMagic(SpellResult aResult);
[[nodiscard]] bool ProvokesFight(SpellResult aResult, const Representation* apTarget);
} // namespace Coop
