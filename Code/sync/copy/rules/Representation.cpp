#include <algorithm>
#include <array>
#include <cmath>
#include <copy/rules/Population.h>
#include <copy/rules/Representation.h>
#include <core/rules/Object.h>
#include <limits>
#include <string_view>

namespace Coop
{
namespace
{
bool ValidPool(const ActorPool& aPool)
{
    return std::isfinite(aPool.permanent) && std::isfinite(aPool.temporary) && std::isfinite(aPool.current) &&
           std::isfinite(aPool.permanent + aPool.temporary);
}

// Skyrim computes modifier writes through the current total. All three components can
// lose precision at the scale of the largest, even at 40 remaining health out of 3000.
ActorPool RoundReadback(ActorPool aSeen, const ActorPool& aTarget)
{
    const auto magnitude =
        std::max({std::abs(aTarget.permanent), std::abs(aTarget.temporary), std::abs(aTarget.current)});
    const float tolerance = std::max(.0001f, 4 * std::numeric_limits<float>::epsilon() * magnitude);
    if (std::abs(aSeen.permanent - aTarget.permanent) <= tolerance)
        aSeen.permanent = aTarget.permanent;
    if (std::abs(aSeen.temporary - aTarget.temporary) <= tolerance)
        aSeen.temporary = aTarget.temporary;
    if (std::abs(aSeen.current - aTarget.current) <= tolerance)
        aSeen.current = aTarget.current;
    return aSeen;
}

void Reconcile(std::vector<PoolWrite>& aWrites, Vital aPool, const ActorPool& aSeen, const ActorPool& aTarget)
{
    const auto seen = RoundReadback(aSeen, aTarget);
    if (seen == aTarget)
        return;
    // Either modifier can change the current value, even if the two original readings agree.
    if (seen.permanent != aTarget.permanent)
        aWrites.push_back({aPool, PoolPart::Permanent, aTarget.permanent});
    if (seen.temporary != aTarget.temporary)
        aWrites.push_back({aPool, PoolPart::Temporary, aTarget.temporary});
    aWrites.push_back({aPool, PoolPart::Current, aTarget.current});
}
} // namespace

CopyLifeAction MaintainCopyLife(CopyVitality aSeen)
{
    if (!aSeen.dead)
        return aSeen.clipDeath ? CopyLifeAction::None : CopyLifeAction::DeferKill;
    if (aSeen.dying && aSeen.lying && !aSeen.paired)
        return CopyLifeAction::FinishDeath;
    return CopyLifeAction::None;
}

BleedoutHold DecideBleedoutHold(bool aCopy, bool aDead, uint8_t aDown, bool aFlagSet, bool aHolding) noexcept
{
    if (aCopy && !aDead && aDown == 8)
        return aFlagSet ? BleedoutHold{BleedoutAction::Keep, aHolding} : BleedoutHold{BleedoutAction::Set, true};
    if (aHolding)
        return {aFlagSet ? BleedoutAction::Clear : BleedoutAction::Keep, false};
    return {BleedoutAction::Keep, false};
}

FurnitureWork DecideFurniture(bool aSeated, const FurnitureReading& aSeen)
{
    if (aSeen.mounted || aSeen.paired)
        return FurnitureWork::Unlink;
    if (aSeen.dead || aSeen.knocked)
        return FurnitureWork::Fall;
    if (!aSeen.controller)
        return FurnitureWork::Unlink;
    return aSeated ? FurnitureWork::Sit : FurnitureWork::Stand;
}

std::vector<FurnitureStep> FurnitureBodies::Steps(BipedState aTarget) const
{
    std::vector<FurnitureStep> steps;
    if (graphsStep && !aTarget.graphsStep)
        steps.push_back(FurnitureStep::Detach);
    if (aTarget.layer)
    {
        if (layer != aTarget.layer || !ownGroup || dynamic || !inWorld)
        {
            steps.push_back(FurnitureStep::Keyframe);
            steps.push_back(FurnitureStep::Layer);
            if (!inWorld)
                steps.push_back(FurnitureStep::Add);
        }
    }
    else
    {
        if (inWorld)
            steps.push_back(FurnitureStep::Remove);
        if (dynamic || inWorld)
            steps.push_back(FurnitureStep::Keyframe);
    }
    if (!graphsStep && aTarget.graphsStep)
        steps.push_back(FurnitureStep::Attach);
    return steps;
}

bool SameCondition(ActorCondition aSeen, const ActorCondition& aTarget)
{
    aSeen.health = RoundReadback(aSeen.health, aTarget.health);
    aSeen.magicka = RoundReadback(aSeen.magicka, aTarget.magicka);
    aSeen.stamina = RoundReadback(aSeen.stamina, aTarget.stamina);
    if (!aTarget.mountOwner)
        aSeen.mountOwner.reset();
    // ProcessTracking consumes gaze directly. A glance alone must never schedule actor-value writes.
    aSeen.gaze = aTarget.gaze;
    if (aTarget.dead)
        aSeen.drawn = aTarget.drawn;
    // The actor's graph owns sit state. Furniture uses a separate, model-aware link.
    aSeen.biped = aTarget.biped;
    aSeen.furniture = aTarget.furniture;
    aSeen.seated = aTarget.seated;
    return aSeen == aTarget;
}

std::vector<PoolWrite> ReconcilePools(const ActorCondition& aSeen, const ActorCondition& aTarget)
{
    std::vector<PoolWrite> writes;
    Reconcile(writes, Vital::Health, aSeen.health, aTarget.health);
    Reconcile(writes, Vital::Magicka, aSeen.magicka, aTarget.magicka);
    Reconcile(writes, Vital::Stamina, aSeen.stamina, aTarget.stamina);
    return writes;
}

bool CanRefreshNpc(const ActorRecord* apRecord, ActorLife aBody)
{
    return apRecord && !apRecord->player && apRecord->actor.body == aBody;
}

bool NeedsPackageRefresh(const Representation& aRow, const NativeActor& aSeen)
{
    return !aRow.askedPackage && CanRefreshNpc(&aRow.record, aSeen.key.body) && aSeen.process &&
           !aSeen.loading && !aSeen.state.dead && aSeen.state.package != aRow.record.actor.state.package;
}

bool StartingNpc(const Representation& aRow)
{
    return !aRow.record.player && (!aRow.binding || aRow.installed != aRow.binding->registration);
}

bool AcceptFactions(PlayerId aSender, const ActorRole* apRole, const ActorFactions& aChange)
{
    if (!apRole || apRole->body != aChange.body || apRole->owner != aSender || aChange.ranks.size() > 1024)
        return false;
    uint32_t previous{};
    for (const auto& [id, rank] : aChange.ranks)
    {
        if (id <= previous || id >= 0xff000000 || rank < 0)
            return false;
        previous = id;
    }
    return true;
}

std::vector<FactionRank> ReconcileFactions(std::span<const FactionRank> aSeen, std::span<const FactionRank> aTarget)
{
    std::vector<FactionRank> changes;
    while (!aSeen.empty() || !aTarget.empty())
    {
        if (aTarget.empty() || (!aSeen.empty() && aSeen.front().faction < aTarget.front().faction))
        {
            changes.push_back({aSeen.front().faction, -1});
            aSeen = aSeen.subspan(1);
            continue;
        }
        const bool present = !aSeen.empty() && aSeen.front().faction == aTarget.front().faction;
        if (!present || aSeen.front().rank != aTarget.front().rank)
            changes.push_back(aTarget.front());
        if (present)
            aSeen = aSeen.subspan(1);
        aTarget = aTarget.subspan(1);
    }
    return changes;
}

bool NeedsDraw(const NativeActor& aSeen, const ActorCondition& aTarget)
{
    return !aSeen.state.dead && !aTarget.dead && (aSeen.weaponChanging || aSeen.state.drawn != aTarget.drawn);
}

std::optional<bool> CorrectDraw(const NativeActor& aSeen, const ActorCondition& aTarget, const uint64_t* apDue,
                                uint64_t aNow)
{
    if (!NeedsDraw(aSeen, aTarget) || (apDue && aNow < *apDue))
        return {};
    // An animation heading the right way can finish itself. A stalled graph gets one grace period.
    if (aSeen.weaponChanging && aSeen.state.drawn != aTarget.drawn && !apDue)
        return {};
    return aTarget.drawn;
}

AppearanceUpdate DecideAppearance(bool aRaceChanged, bool aHasModel)
{
    if (!aRaceChanged)
        return AppearanceUpdate::Parts;
    return aHasModel ? AppearanceUpdate::SwitchRaceAndRebuild : AppearanceUpdate::SwitchRace;
}

uint8_t AppearanceEquipFlags(AppearanceUpdate aUpdate) noexcept
{
    return aUpdate == AppearanceUpdate::SwitchRaceAndRebuild ? 0x34 : 0;
}

bool CanRender(BuildStep aStep)
{
    // The body, its equipment and the graph are usable while a value write or trim settles.
    return aStep == BuildStep::Ready || aStep == BuildStep::State || aStep == BuildStep::Trim;
}

bool DressedForDisplay(BuildStep aNext, const ActorCondition& aSeen, const ActorCondition& aTarget)
{
    // Pools settle independently and gaze comes from a different reader.
    if (!CanRender(aNext) || aSeen.alpha != aTarget.alpha || aSeen.dead != aTarget.dead)
        return false;
    return aTarget.dead || (aSeen.drawn == aTarget.drawn && aSeen.sneaking == aTarget.sneaking &&
                            aSeen.blocking == aTarget.blocking && aSeen.down == aTarget.down);
}

const GraphTime* PlayedBy(const ActorKey& aKey, std::span<const GraphTime> aPlayed)
{
    // Animation publishes one completed job per subject in subject order.
    const auto pose = std::ranges::lower_bound(aPlayed, aKey.body.actor, {},
                                               [](const GraphTime& aTime) { return aTime.actor.body.actor; });
    return pose == aPlayed.end() || pose->actor != aKey ? nullptr : &*pose;
}

std::optional<uint64_t> PlayedThrough(const ActorKey& aKey, std::span<const GraphTime> aPlayed)
{
    const auto* pose = PlayedBy(aKey, aPlayed);
    return pose ? std::optional(pose->tick) : std::nullopt;
}

uint64_t ShowFrom(uint64_t aReceived, uint64_t aDue, bool aLevel)
{
    return aLevel ? std::min(aReceived, aDue) : aReceived;
}

std::string_view WaitingFor(bool aBuilt, bool aLanded, bool aPosed, bool aDressed)
{
    if (!aBuilt)
        return "build";
    if (!aLanded)
        return "position";
    if (!aPosed)
        return "pose";
    if (!aDressed)
        return "state";
    return {};
}

void RestartFirstFrame(FirstFrameClock& aClock, uint64_t aNow)
{
    aClock.since = aNow;
    aClock.running = 0;
}

FirstFrameClock RunFirstFrame(FirstFrameClock aClock, uint64_t aNow)
{
    constexpr uint64_t kLongestFrame = 100;
    const auto last = std::max(aClock.since, aClock.checked);
    aClock.running += std::min(aNow - std::min(aNow, last), kLongestFrame);
    aClock.checked = aNow;
    return aClock;
}

bool HoldFirstFrame(std::string_view aReason, uint64_t aRunning)
{
    // A visible, imperfectly dressed enemy is safer than an invisible attacker.
    return !aReason.empty() && aRunning < 1000;
}

FirstFrameClock StartFirstFrame(FirstFrameClock aClock, uint64_t aNow, bool aPlayer, bool aLanded,
                                bool aOwnerElsewhere)
{
    // A player still loading elsewhere attacks nobody: its deadline starts with its first report here.
    if (!aPlayer || aLanded || !aOwnerElsewhere)
    {
        aClock.away.reset();
        return aClock;
    }
    RestartFirstFrame(aClock, aNow);
    if (!aClock.away)
        aClock.away = aNow - std::min(aNow, aClock.awayMs);
    aClock.awayMs = aNow - std::min(aNow, *aClock.away);
    return aClock;
}

bool ReadyToShow(const ActorKey& aKey, bool aPositioned, std::optional<uint64_t> aPoint,
                 std::optional<uint64_t> aThrough)
{
    return aKey.model && aPositioned && (!aPoint || (aThrough && *aThrough >= *aPoint));
}

bool CanRegister(const ActorRole* apCurrent, ActorLife aBody, bool aRetired)
{
    return !apCurrent && !aRetired && aBody.actor != SubjectId{} && aBody.life != LifeId{};
}

LifeStep DecideLife(const ActorRole* apRole, PlayerId aPlayer, ActorLife aBody, bool aAlive, bool aRetired)
{
    if (!apRole || !apRole->player || apRole->owner != aPlayer || apRole->body.actor != aBody.actor ||
        aBody.life == LifeId{} || aRetired)
        return LifeStep::Reject;
    if (apRole->body != aBody)
        return LifeStep::Replace;
    if (apRole->alive == aAlive)
        return LifeStep::Retain;
    return aAlive ? LifeStep::Reject : LifeStep::Die;
}

std::optional<ActorRecord> DecideActorReport(PlayerId aHost, PlayerId aSender, const ActorRole* apRole,
                                             const ActorReport& aReport, bool aRetired)
{
    if (apRole)
    {
        if (apRole->body != aReport.body || apRole->owner != aSender || (!apRole->player && aSender != aHost) ||
            (!apRole->alive && !aReport.state.dead) || (apRole->player && apRole->alive && aReport.state.dead))
            return {};
    }
    else if (aSender != aHost || !CanRegister(apRole, aReport.body, aRetired))
        return {};

    const auto& looks = aReport.looks;
    const auto& state = aReport.state;
    if (state.raised && (state.dead || aSender != aHost || (apRole && apRole->player)))
        return {};
    if (state.biped.layer && state.biped.layer != 8 && state.biped.layer != 33)
        return {};
    if (state.scene >= 0xff000000 || state.package >= 0xff000000 ||
        (state.furniture != ObjectId{} && (!state.seated || !ValidObject(state.furniture))))
        return {};
    if (state.mountOwner && (aSender != aHost || (apRole && apRole->player) || *state.mountOwner >= 0xff000000))
        return {};
    if (state.down && state.down != 7 && state.down != 8)
        return {};
    // SetAlpha (54746) stores an instant change as 2 + opacity. See actor-state.md.
    constexpr float kInstantAlpha = 2.f;
    if (!looks.base || !looks.race || !std::isfinite(looks.weight) || looks.weight < 0 || looks.weight > 100 ||
        !ValidPool(state.health) || !ValidPool(state.magicka) || !ValidPool(state.stamina) ||
        !std::isfinite(state.alpha) || state.alpha < 0 || state.alpha > kInstantAlpha + 1 ||
        (state.alpha > 1 && state.alpha < kInstantAlpha) || state.level > UINT16_MAX ||
        aReport.hands.voice >= 0xff000000 || !ValidLook(aReport.body, state.gaze))
        return {};
    if (looks.name.size() > 256 || looks.name.find('\0') != std::string::npos ||
        std::ranges::any_of(looks.face.sliders, [](float aSlider) { return !std::isfinite(aSlider); }) ||
        std::ranges::any_of(looks.tints, [](const Tints::Entry& aTint) {
            return !std::isfinite(aTint.Alpha) || aTint.Alpha < 0 || aTint.Alpha > 1 || aTint.Name.size() > 512 ||
                   aTint.Name.find("..") != std::string::npos || aTint.Name.find(':') != std::string::npos ||
                   aTint.Name.find('\0') != std::string::npos;
        }))
        return {};
    if (std::ranges::any_of(aReport.inventory,
                            [](const Garment& aItem) { return !aItem.count || aItem.item == ItemId{}; }))
        return {};
    return ActorRecord{aSender, apRole && apRole->player, aReport};
}

bool CanRetire(PlayerId aHost, PlayerId aSender, const ActorRole* apRole, ActorLife aBody)
{
    return aSender == aHost && apRole && !apRole->player && apRole->body == aBody;
}

bool ValidLook(ActorLife aBody, const Gaze& aLook)
{
    return aLook.slot < 6 && aLook.marker < 0xff000000 && !(aLook.aiming && (aLook.marker || aLook.target)) &&
           (!aLook.target || (!aLook.marker && *aLook.target != aBody && aLook.target->actor != SubjectId{} &&
                              aLook.target->life != LifeId{}));
}

std::optional<BuildRetry> RetryBuild(BuildStep aAttempted, BuildStep aNext, const ActorRecord& aRecord,
                                     const std::optional<NativeActor>& aSeen, const BuildRetry* apPrevious,
                                     uint64_t aNow)
{
    if (aNext == BuildStep::State && aSeen && NeedsDraw(*aSeen, aRecord.actor.state))
    {
        if (apPrevious && apPrevious->step == aNext && (aAttempted != aNext || aNow < apPrevious->due))
            return *apPrevious;
        if (aAttempted == aNext)
            return BuildRetry{aNext, aNow + 250};
    }
    // Placed references wake on attachment. A failed local spawn has no handle to observe yet.
    if (aNext != BuildStep::Create || aAttempted != aNext || aSeen || KindOf(aRecord) == CopyKind::Placed)
        return {};
    constexpr std::array delays{250u, 1000u, 2000u};
    const auto attempt = apPrevious && apPrevious->step == aNext ? apPrevious->attempt : 0;
    if (attempt == delays.size())
        return {};
    return BuildRetry{aNext, aNow + delays[attempt], attempt + 1};
}

BuildWork AfterBuild(BuildStep aAttempted, BuildStep aNext, const std::optional<ActorKey>& aBefore,
                     const std::optional<ActorKey>& aAfter)
{
    if (aNext == BuildStep::Wait || aNext == BuildStep::Ready || aNext == BuildStep::Gone || aNext == BuildStep::Stale)
        return BuildWork::Sleep;
    if (aNext != aAttempted || aBefore != aAfter)
        return BuildWork::Apply;
    // Equipment can finish on a later frame without changing the model or graph.
    // Actor-value callbacks already wake the same registration after a state write.
    if (aNext == BuildStep::Inventory || aNext == BuildStep::Hands)
        return BuildWork::Observe;
    return BuildWork::Sleep;
}

bool EquipmentInstalled(BuildStep aAttempted, BuildStep aNext)
{
    return (aAttempted == BuildStep::Inventory || aAttempted == BuildStep::Hands) && aAttempted != aNext &&
           aNext != BuildStep::Stale && aNext != BuildStep::Gone;
}

bool PresentHere(PlayerId aHere, const ActorRecord& aRecord)
{
    return aHere != aRecord.owner;
}

bool MatchesLife(const Representation* apRow, ActorLife aBody)
{
    return apRow && apRow->record.actor.body == aBody;
}

bool CanKeepShowing(const Representation& aCurrent, const ActorRecord& aNext)
{
    const auto& before = aCurrent.record.actor;
    const auto& after = aNext.actor;
    // A new aim or health sample leaves the installed model usable.
    return aCurrent.ready && aCurrent.record.owner == aNext.owner && before.body == after.body &&
           before.looks == after.looks && before.inventory == after.inventory && before.hands == after.hands;
}

bool CurrentCallback(const Representation* apRow, const ActorKey& aKey)
{
    return MatchesLife(apRow, aKey.body) && apRow->binding == aKey;
}

bool AcceptChange(WorldId aWorld, const Representation* apRow, const RegistrationChange& aChange)
{
    const auto& old = aChange.previous;
    if (!MatchesLife(apRow, old.body) || old.world != aWorld)
        return false;
    if (apRow->binding ? apRow->binding != old : old != ActorKey{aWorld, old.body})
        return false;
    const auto& next = aChange.replacement;
    return !next || (next->world == aWorld && next->body == old.body && next->registration && next->form);
}

bool RemovalBlocked(const ActorLife& aBody, const std::optional<NativeActor>& aSeen)
{
    return aSeen && aSeen->key.body == aBody;
}

bool AllowEngineActivity(bool aCopy, Activity aActivity, bool aReadyToRender)
{
    return !aCopy || (aActivity == Activity::Render && aReadyToRender);
}

bool AllowActivity(const CopyView* apView, const ActorKey& aKey, bool aNpc, Activity aActivity)
{
    if (!apView)
        return true;
    if (apView->world != aKey.world || apView->retired.contains({aKey.body.actor, aKey.body.life}))
        return false;
    const auto it = apView->actors.find(aKey.body.actor);
    if (it == apView->actors.end())
        return aNpc ? apView->here == apView->host : aKey.body == apView->local;
    const auto& row = it->second;
    if (!MatchesLife(&row, aKey.body))
        return false;
    return AllowEngineActivity(PresentHere(apView->here, row.record), aActivity,
                               row.ready && CurrentCallback(&row, aKey));
}

namespace
{
// BSFixedString returns the first spelling interned on this game.
bool SameDisplayName(std::string_view aLeft, std::string_view aRight)
{
    const auto fold = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; };
    return std::ranges::equal(aLeft, aRight, {}, fold, fold);
}
} // namespace

NpcChoice ChooseNpc(const NativeActor& aSeen, const Appearance& aTarget)
{
    NpcChoice result;
    if (!aTarget.base || aTarget.base >= 0xff000000)
        return result;
    if (aSeen.npcBase >= 0xff000000 && aSeen.looks.base != aTarget.base)
        result.pick = aTarget.base;
    if (!aTarget.name.empty() && (result.pick || !SameDisplayName(aSeen.looks.name, aTarget.name)))
        result.name = aTarget.name;
    return result;
}

BuildStep DecideBuild(WorldId aWorld, ActorLife aBody, const ActorReport* apTarget,
                      const std::optional<ActorKey>& aBinding, const std::optional<NativeActor>& aSeen,
                      bool aStartingNpc, CopyKind aKind)
{
    if (!aSeen)
        return apTarget ? BuildStep::Create : BuildStep::Gone;

    const auto& key = aSeen->key;
    if (key.world != aWorld || key.body != aBody || !key.form || !key.registration ||
        (aBinding && (key.registration != aBinding->registration || key.form != aBinding->form)))
        return BuildStep::Stale;
    if (!apTarget)
        return BuildStep::Retire;

    if (aSeen->loading)
        return BuildStep::Wait;

    const auto& seen = aSeen->looks;
    const auto& want = apTarget->looks;
    // An NPC's copy can only choose a base and a name. Each game may give the same NPC its own face.
    if (aSeen->npcBase)
    {
        const auto choice = ChooseNpc(*aSeen, want);
        if (choice.pick || !choice.name.empty())
            return BuildStep::Appearance;
    }
    else if (seen.base != want.base || seen.race != want.race || !SameDisplayName(seen.name, want.name) ||
             seen.female != want.female || seen.weight != want.weight || seen.face != want.face)
        return BuildStep::Appearance;
    if (!key.model)
        return BuildStep::Wait;
    // Only a new life may stand a placed corpse up. An old living sample can still be
    // current when a kill move has already killed the installed actor.
    if (aStartingNpc && !apTarget->state.dead &&
        (aSeen->state.dead || (apTarget->state.raised && !aSeen->state.raised)))
        return aSeen->awaitingDeath ? BuildStep::Wait : BuildStep::Revive;
    // A transformation can leave human tints on a model with no paint target. A material
    // appearing later wakes the copy again, independently of its outfit and graph.
    if (aSeen->faceMaterial && seen.tints != want.tints)
        return BuildStep::Paint;
    if (aSeen->inventory != apTarget->inventory)
        return BuildStep::Inventory;
    if (!aSeen->process)
        return BuildStep::Wait;
    if (aSeen->hands != apTarget->hands)
        return BuildStep::Hands;
    if (NeedsDraw(*aSeen, apTarget->state) || !SameCondition(aSeen->state, apTarget->state))
        return BuildStep::State;
    if (!ExcessCopyItems(aKind, aSeen->carried, aSeen->inventory, aSeen->hands, apTarget->inventory, apTarget->hands)
             .empty())
        return BuildStep::Trim;
    return BuildStep::Ready;
}

namespace
{
void NeedItem(std::map<ItemId, int32_t>& aNeeded, ItemId aItem, int32_t aCount)
{
    if (aItem != ItemId{})
        aNeeded[aItem] = std::max(aNeeded[aItem], aCount);
}

void NeedOutfit(std::map<ItemId, int32_t>& aNeeded, std::span<const Garment> aWorn, const Hands& aHands)
{
    for (const auto& item : aWorn)
        if (item.worn)
            NeedItem(aNeeded, item.item, 1);
    if (aHands.both)
    {
        NeedItem(aNeeded, aHands.right, 1);
        return;
    }
    const int32_t count = aHands.left == aHands.right ? 2 : 1;
    NeedItem(aNeeded, aHands.left, count);
    NeedItem(aNeeded, aHands.right, count);
}

int32_t KeptCount(const std::map<ItemId, int32_t>& aNeeded, ItemId aItem)
{
    const auto it = aNeeded.find(aItem);
    return it == aNeeded.end() ? 0 : it->second;
}
} // namespace

std::vector<CopyDrop> ExcessCopyItems(CopyKind aKind, const std::map<ItemId, int32_t>& aCarried,
                                      std::span<const Garment> aWorn, const Hands& aHands,
                                      std::span<const Garment> aTargetWorn, const Hands& aTargetHands)
{
    if (aKind != CopyKind::Player)
        return {};
    std::map<ItemId, int32_t> needed;
    NeedOutfit(needed, aWorn, aHands);
    NeedOutfit(needed, aTargetWorn, aTargetHands);
    std::vector<CopyDrop> drops;
    for (const auto& [item, carried] : aCarried)
        if (const int32_t keep = KeptCount(needed, item); carried > keep)
            drops.push_back({item, carried - keep});
    return drops;
}
} // namespace Coop
