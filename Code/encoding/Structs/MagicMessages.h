#pragma once

#include <Wire/Message.h>
#include <Structs/ActorWhereabouts.h>
#include <Structs/BodyFrame.h>
#include <Structs/GameId.h>
#include <Structs/GraphOps.h>
#include <Structs/Inventory.h>
#include <Structs/Perks.h>
#include <Structs/Recipe.h>
#include <Structs/RecordPart.h>
#include <Structs/ScriptValue.h>
#include <Wire/Archive.h>
#include <Wire/Buffer.h>
#include <algorithm>
#include <array>
#include <optional>

namespace Payloads
{
struct InterruptCast
{
    bool operator==(const InterruptCast&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(CasterId, CastingSource); }

    uint32_t CasterId{};
    int32_t CastingSource{};
};

struct AddTarget
{
    bool operator==(const AddTarget&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(TargetId, CasterId, SpellId, EffectId, Magnitude, IsDualCasting, ApplyHealPerkBonus, ApplyStaminaPerkBonus); }

    uint32_t TargetId{};
    uint32_t CasterId{};
    GameId SpellId{};
    GameId EffectId{};
    float Magnitude{};
    bool IsDualCasting{};
    bool ApplyHealPerkBonus{};
    bool ApplyStaminaPerkBonus{};
};

struct RemoveSpell
{
    bool operator==(const RemoveSpell&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(TargetId, SpellId); }

    uint32_t TargetId{};
    GameId SpellId{};
};

// An actor's active magic effects, from its owner: those that show on it (a hit shader or hit art: burning, frost, a
// healing glow), whose visuals copies play, and every one it holds, which copies answer to "has this effect".
struct ActiveEffects
{
    bool operator==(const ActiveEffects&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(SessionId, Wire::ClampedList(EffectIds, kMaxEffects), Wire::ClampedList(Held, kMaxEffects)); }

    struct Held
    {
        GameId Spell{};
        GameId Effect{};
        bool SpellTarget = true; // counts for IsSpellTarget (OwnerEffects)
        bool operator==(const Held&) const noexcept = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Spell, Effect, SpellTarget); }
    };

    uint32_t SessionId{};
    std::vector<GameId> EffectIds{}; // at most kMaxEffects each
    std::vector<Held> Held{};
    static constexpr size_t kMaxEffects = 256; // also a character's announcement and spawn's lists
};

// An effect's visuals that play once (no FX Persist) just started on one of the owner's actors: its copies play them.
struct EffectFlash
{
    bool operator==(const EffectFlash&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(SessionId, EffectId); }

    uint32_t SessionId{};
    GameId EffectId{};
};
} // namespace Payloads

struct InterruptCastRequest final : MessageOf<Payloads::InterruptCast, kInterruptCastRequest> {};
struct NotifyInterruptCast final : MessageOf<Payloads::InterruptCast, kNotifyInterruptCast> {};
struct AddTargetRequest final : MessageOf<Payloads::AddTarget, kAddTargetRequest> {};
struct NotifyAddTarget final : MessageOf<Payloads::AddTarget, kNotifyAddTarget> {};
struct RemoveSpellRequest final : MessageOf<Payloads::RemoveSpell, kRemoveSpellRequest> {};
struct NotifyRemoveSpell final : MessageOf<Payloads::RemoveSpell, kNotifyRemoveSpell> {};
struct RequestActiveEffects final : MessageOf<Payloads::ActiveEffects, kRequestActiveEffects> {};
struct NotifyActiveEffects final : MessageOf<Payloads::ActiveEffects, kNotifyActiveEffects> {};
struct EffectFlashRequest final : MessageOf<Payloads::EffectFlash, kEffectFlashRequest> {};
struct NotifyEffectFlash final : MessageOf<Payloads::EffectFlash, kNotifyEffectFlash> {};

namespace Payloads
{
// A guest's player cast a summon on itself: the host's game puts that effect on the guest's copy, so the host's engine
// makes the summon (docs/re/systems/summons.md).
struct Summon
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(SpellId, EffectId, Magnitude, Location, DualCast);
    }
    bool operator==(const Summon&) const noexcept = default;

    GameId SpellId;
    GameId EffectId; // its summon effect (MGEF)
    float Magnitude{};
    std::array<float, 3> Location{}; // AddTargetData's point (+0x30), the placement's input
    bool DualCast{};
};
} // namespace Payloads
struct SummonRequest final : MessageOf<Payloads::Summon, kSummonRequest> {};
