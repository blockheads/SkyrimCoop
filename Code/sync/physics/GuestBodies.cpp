#include <physics/GuestBodies.h>

#include <core/SessionIds.h>

#include <physics/IBodyBridge.h>
#include <physics/BodyPrediction.h>
#include <physics/BodyTolerances.h>

#include <core/FormIdComponent.h>
#include <core/LocalComponent.h>
#include <core/RemoteComponent.h>
#include <Structs/PhysicsMessages.h>
#include <core/Slice.h>
#include <core/TransportService.h>
#include <physics/BodyLog.h>
#include <core/World.h>

#include <algorithm>
#include <ranges>

namespace
{
// States per message: about 1 KB, under a datagram's MTU (an unreliable fragment lost loses the packet).
constexpr size_t kStatesPerMessage = 24;
} // namespace

GuestBodies::GuestBodies(World& aWorld, IGuestEngine& aEngine) noexcept
    : m_world(aWorld)
    , m_engine(aEngine)
{
    m_world.ctx().at<BodyService>().SetKeeper(this);
}

GuestBodies::~GuestBodies() noexcept
{
    for (auto& [cSession, fall] : m_falls)
        *fall.Falling = false;
    m_world.ctx().at<BodyService>().SetKeeper(nullptr);
}

void GuestBodies::Took(const BodyKey& acKey, const char* acpHow, std::vector<BodyKey>& aTaken) noexcept
{
    m_rests.erase(acKey);
    m_confirmed.erase(acKey);
    m_world.ctx().at<BodyService>().DropRagdollRest(acKey);
    if (std::ranges::find(aTaken, acKey) == aTaken.end())
        aTaken.push_back(acKey);
    m_engine.FollowOwn(acKey);
    spdlog::info("GuestBodies: this game's player {} the host's {}", acpHow, BodyLog::Describe(acKey));
}

void GuestBodies::Drop(const BodyKey& acKey, bool aKeepHeld) noexcept
{
    m_world.ctx().at<IBodyBridge&>().SetMoving(acKey, false);
    m_stream.Forget(acKey);
    m_motions.Forget(acKey);
    m_rests.erase(acKey);
    if (!aKeepHeld)
        m_held.erase(acKey);
    m_last.erase(acKey);
}

bool GuestBodies::SimulatesActor(uint32_t aSessionId) const noexcept
{
    return std::ranges::any_of(m_authority.Bodies(kMe), [aSessionId](const BodyKey& acKey) { return acKey.Actor == aSessionId; });
}

bool GuestBodies::ScriptKeyframed(const BodyKey& acKey) const noexcept
{
    if (acKey.Actor || m_authority.Is(acKey, kMe))
        return false;
    const auto cRead = m_world.ctx().at<IBodyBridge&>().Read(acKey);
    return cRead && !cRead->Dynamic;
}

bool GuestBodies::Elsewhere(const BodyKey& acKey) const noexcept
{
    const auto it = m_newest.find(acKey);
    if (acKey.Actor || it == m_newest.end() || m_authority.Is(acKey, kMe))
        return false;
    const auto cRead = m_world.ctx().at<IBodyBridge&>().Read(acKey);
    return cRead && glm::distance(cRead->Position, it->second) > BodyTolerances::kPlaceFar;
}

RagdollFall GuestBodies::TakeRagdoll(uint32_t aSessionId, uint64_t aTick) noexcept
{
    Fall& fall = m_falls[aSessionId];
    if (fall.Falling)
        *fall.Falling = false;
    fall = {.Falling = std::make_shared<bool>(true), .Until = aTick + kKilledMs};
    return RagdollFall{fall.Falling};
}

void GuestBodies::RunFalls(uint64_t aTick, std::vector<BodyKey>& aTaken) noexcept
{
    std::erase_if(m_falls, [&](auto& aFall) {
        auto& [cSession, fall] = aFall;
        if (!fall.Taken)
        {
            for (const BodyFrame& cFrame : m_engine.ReadCorpse(Utils::GetFormIdBySessionId(cSession), cSession))
                if (m_authority.Touch(cFrame.Key, kMe, aTick))
                {
                    Took(cFrame.Key, "kills", aTaken);
                    fall.Taken = true;
                }
            if (fall.Taken || aTick < fall.Until)
                return false;
        }
        else if (std::ranges::any_of(m_authority.Bodies(kMe), [&](const BodyKey& acKey) {
                     const auto cMine = m_authority.Own(acKey, kMe);
                     return acKey.Actor == cSession && cMine && !cMine->AtRest();
                 }))
            return false;
        *fall.Falling = false;
        return true;
    });
}

void GuestBodies::TakeHands(uint64_t aTick, std::map<BodyKey, BodyFrame>& aHeld, std::vector<BodyKey>& aTaken) noexcept
{
    const auto cTake = [&](const BodyKey& acKey, const char* acpHow) {
        const auto cWas = m_authority.Own(acKey, kMe);
        if (Elsewhere(acKey) || ScriptKeyframed(acKey))
            return;
        if (m_authority.Touch(acKey, kMe, aTick) && !(cWas && !cWas->AtRest()))
            Took(acKey, acpHow, aTaken);
    };
    // Its player's drop falls as this game's physics drops it.
    for (const BodyKey& cKey : m_engine.TakeAdoptedDrops())
        cTake(cKey, "dropped");
    for (const BodyKey& cKey : m_engine.TakePushes())
        cTake(cKey, "pushes");
    for (const BodyKey& cKey : m_engine.TakeHits())
        cTake(cKey, "hits");
    RunFalls(aTick, aTaken);

    for (const BodyFrame& cFrame : m_engine.ReadHeld(CopySessions()))
        aHeld[cFrame.Key] = cFrame;
    for (auto it = m_held.begin(); it != m_held.end();)
    {
        if (aHeld.contains(*it))
        {
            ++it;
            continue;
        }
        if (const auto cMine = m_authority.Own(*it, kMe))
        {
            spdlog::info("GuestBodies: this game's player let go of the host's {}", BodyLog::Describe(*it));
            m_authority.Release(*cMine);
        }
        it = m_held.erase(it);
    }
    for (const auto& [cKey, cFrame] : aHeld)
    {
        const auto cWas = m_authority.Own(cKey, kMe);
        if (m_held.contains(cKey) || ScriptKeyframed(cKey) || !m_authority.Grab(cKey, kMe, aTick))
            continue;
        m_held.insert(cKey);
        if (!(cWas && !cWas->AtRest()))
            Took(cKey, "holds", aTaken);
    }
}

std::vector<BodyKey> GuestBodies::Update(uint64_t aTick) noexcept
{
    auto& bridge = m_world.ctx().at<IBodyBridge&>();
    std::vector<BodyKey> taken;
    std::map<BodyKey, BodyFrame> held;
    auto own = m_engine.TakeOwnBodies(aTick, CopySessions());
    TakeHands(aTick, held, taken);

    // What its bodies touch, recursively (Havok's collision entries: 64648).
    std::vector<BodyKey> mine;
    for (const BodyKey& cKey : m_authority.Bodies(kMe))
        if (!cKey.Actor)
            mine.push_back(cKey);
    const auto cContacts = mine.empty() ? std::vector<std::pair<BodyKey, BodyKey>>{} : bridge.ReadTouching(mine);
    std::vector<std::pair<BodyKey, std::optional<BodyPose>>> paired;
    for (const auto& [cMine, cOther] : cContacts)
        if (const auto cRead = bridge.Read(cOther))
            paired.emplace_back(cOther, BodyPose{.Key = cOther, .Position = cRead->Position, .Rotation = cRead->Rotation});
    m_paired.Update(paired, [this](const BodyKey& acKey) -> std::optional<BodyPose> {
        const auto it = m_hostRests.find(acKey);
        return it != m_hostRests.end() ? std::optional(it->second) : std::nullopt;
    });
    for (const BodyKey& cKey : m_authority.Spread(kMe, cContacts, aTick, [this](const BodyKey& acKey) { return m_paired.Moved(acKey) && !Elsewhere(acKey) && !ScriptKeyframed(acKey); }))
        Took(cKey, "knocks", taken);

    // Its bodies not awake here are still; a pile rests as one.
    std::set<BodyKey> awake;
    for (const BodyFrame& cFrame : own.Objects)
    {
        awake.insert(cFrame.Key);
        m_last[cFrame.Key] = {.Key = cFrame.Key, .Position = cFrame.Position, .Rotation = cFrame.Rotation};
    }
    for (const BodyPose& cRested : own.ObjectsRested)
        m_last[cRested.Key] = cRested;
    // Its player's own ragdoll rests by its record part (Ragdoll), not here.
    const uint32_t cPlayer = PlayerId();
    std::set<BodyKey> still;
    for (const BodyKey& cKey : m_authority.Bodies(kMe))
        if ((!cKey.Actor || cKey.Actor != cPlayer) && !awake.contains(cKey) && !held.contains(cKey))
            still.insert(cKey);
    for (const BodyKey& cKey : m_authority.Rest(kMe, still, cContacts, aTick))
    {
        const auto cRead = cKey.Actor ? std::nullopt : bridge.Read(cKey);
        const auto cLast = m_last.find(cKey);
        if (!cRead && cLast == m_last.end())
            continue;
        BodyPose rest = cRead ? BodyPose{.Key = cKey, .Position = cRead->Position, .Rotation = cRead->Rotation} : cLast->second;
        m_rests[cKey] = rest;
        bridge.SetMoving(cKey, false);
        spdlog::info("GuestBodies: the host's {} rests where this game's player put it, at ({:.0f}, {:.0f}, {:.0f})", BodyLog::Describe(cKey),
                     rest.Position.x, rest.Position.y, rest.Position.z);
    }

    // Its states: held, moving (free fall marked), and its rests until confirmed. movers[i] is moving[i]'s proof.
    std::vector<BodyFrame> moving;
    std::vector<OwnedBody> movers;
    for (const BodyFrame& cFrame : own.Objects)
        if (const auto cMine = m_authority.Own(cFrame.Key, kMe); cMine && !held.contains(cFrame.Key) && !cMine->AtRest())
        {
            moving.push_back(cFrame);
            movers.push_back(*cMine);
        }
    // Its bodies lying still (a capsule leans on one, its pile waits): read where they are, so the stream keeps the
    // host hearing from this game (BodyTolerances::kSilentMs).
    for (const BodyKey& cKey : m_authority.Bodies(kMe))
    {
        const auto cMine = m_authority.Own(cKey, kMe);
        if (!cMine || cMine->AtRest() || awake.contains(cKey) || held.contains(cKey) || (cKey.Actor && cKey.Actor == cPlayer))
            continue;
        if (const auto cRead = cKey.Actor ? std::nullopt : bridge.Read(cKey))
            moving.push_back({.Key = cKey, .Position = cRead->Position, .Rotation = cRead->Rotation, .LinearVelocity = cRead->LinearVelocity,
                              .AngularVelocity = cRead->AngularVelocity});
        else if (const auto cLast = m_last.find(cKey); cLast != m_last.end())
            moving.push_back({.Key = cKey, .Position = cLast->second.Position, .Rotation = cLast->second.Rotation});
        else
            continue;
        movers.push_back(*cMine);
    }
    m_motions.Mark(moving, aTick);
    std::vector<BodyState> states;
    states.reserve(moving.size());
    for (const auto& [cMover, cFrame] : std::views::zip(movers, moving))
        states.push_back(BodyAuthority::Publish(cMover, cFrame));
    for (const auto& [cKey, cFrame] : held)
        if (const auto cMine = m_authority.Own(cKey, kMe))
            states.push_back(BodyAuthority::Publish(*cMine, cFrame));
    for (const auto& [cKey, cRest] : m_rests)
        states.push_back(m_authority.Stamp({.Key = cKey, .Position = cRest.Position, .Rotation = cRest.Rotation}, kMe));
    Ragdoll(aTick, own, states);

    BodyStatesRequest request;
    request.Tick = aTick;
    request.States = m_stream.Due(states, aTick);
    // What this game's physics moved alone that the host never sent: the host is told, its state comes back.
    for (const BodyPose& cMoved : own.Moved)
        if (!m_authority.Is(cMoved.Key, kMe) && !m_heard.contains(cMoved.Key) && m_hinted.try_emplace(cMoved.Key, 0, cMoved).second)
            spdlog::info("GuestBodies: this game moved the host's {} by itself", BodyLog::Describe(cMoved.Key));
    // Unreliable: again until the host's state comes.
    for (auto& [cKey, hint] : m_hinted)
        if (!hint.first || aTick >= hint.first + kHintMs)
        {
            hint.first = aTick;
            request.States.push_back({.Frame = {.Key = cKey, .Position = hint.second.Position, .Rotation = hint.second.Rotation}, .AtRest = true});
        }
    for (size_t first = 0; first < request.States.size(); first += kStatesPerMessage)
    {
        BodyStatesRequest part;
        part.Tick = aTick;
        const auto cShare = Slice(request.States, first, kStatesPerMessage);
        part.States.assign(cShare.begin(), cShare.end());
        m_world.GetTransport().Send(part);
    }
    return taken;
}

bool GuestBodies::Hears(const BodyState& acState) noexcept
{
    const BodyKey& cKey = acState.Frame.Key;
    if (acState.ConfirmOnly)
    {
        // Confirmation/release of a retired or superseded claim: drop local ownership cleanly without applying a pose.
        if (m_authority.Is(cKey, kMe))
        {
            const auto cHeard = m_authority.Hear(acState, kMe);
            if (!m_authority.Is(cKey, kMe))
            {
                Drop(cKey, acState.Rejected);
                auto& bodies = m_world.ctx().at<BodyService>();
                if (!acState.Rejected && cHeard == BodyAuthority::Heard::kConfirmed)
                    bodies.DropRagdollRest(cKey);
                bodies.Reopen(cKey);
            }
        }
        return false;
    }
    m_heard.insert(cKey);
    m_newest[cKey] = acState.Frame.Position;
    if (acState.AtRest)
        m_hostRests[cKey] = {.Key = cKey, .Position = acState.Frame.Position, .Rotation = acState.Frame.Rotation};
    m_hinted.erase(cKey);
    // Its own rest come back on the stream (repeats, refreshes): it lies there already.
    if (const auto it = m_confirmed.find(cKey); it != m_confirmed.end())
    {
        const auto cApart = BodyPrediction::Between(it->second.Frame, acState.Frame);
        if (acState.AtRest && acState.Author == BodyAuthor::kNone && acState.AuthSeq == it->second.AuthSeq &&
            cApart.Distance < BodyTolerances::kSameDistance && cApart.Angle < BodyTolerances::kStillAngle)
            return false;
        m_confirmed.erase(it);
    }
    const bool cWasMine = m_authority.Is(cKey, kMe);
    const auto cHeard = m_authority.Hear(acState, kMe);
    // Its player's corpse another player drags: played here from the host's states until it rests.
    if (cKey.Actor && cKey.Actor == PlayerId() && !acState.AtRest)
    {
        if (acState.Author == BodyAuthor::kOther)
            m_playedOwn.insert(cKey);
        else if (acState.Author == BodyAuthor::kNone)
        {
            // Nobody moves it (its mover left): this game's physics has it again, never the host's last frame of it.
            if (m_playedOwn.erase(cKey))
            {
                m_authority.Retire(cKey);
                m_world.ctx().at<BodyService>().Forget(cKey);
                if (m_playedOwn.empty())
                    m_engine.FollowOwnRagdoll();
            }
            return false;
        }
    }
    if (cWasMine && !m_authority.Is(cKey, kMe))
    {
        if (cHeard == BodyAuthority::Heard::kConfirmed)
        {
            // Its numbers can meet the host's taking it back (its rest lost): only its own pose confirms it.
            const auto cRest = m_rests.find(cKey);
            const bool cOwn = cRest != m_rests.end() &&
                              BodyPrediction::Between({.Position = cRest->second.Position, .Rotation = cRest->second.Rotation}, acState.Frame).Distance <
                                  BodyTolerances::kSameDistance;
            spdlog::info("GuestBodies: the host {} this game's rest of {}", cOwn ? "confirmed" : "took back", BodyLog::Describe(cKey));
            Drop(cKey);
            if (!cOwn)
            {
                m_world.ctx().at<BodyService>().Reopen(cKey);
                return true;
            }
            m_confirmed[cKey] = acState;
            m_world.ctx().at<BodyService>().DropRagdollRest(cKey);
        }
        else
        {
            spdlog::info("GuestBodies: the host's {} is another's: this game yields it", BodyLog::Describe(cKey));
            Drop(cKey);
            m_world.ctx().at<BodyService>().Reopen(cKey);
        }
    }
    return cHeard == BodyAuthority::Heard::kApply;
}

void GuestBodies::Ragdoll(uint64_t aTick, IGuestEngine::OwnBodies& aOwn, std::vector<BodyState>& aStates) noexcept
{
    if (aOwn.Ragdoll.empty() && aOwn.RagdollRested.empty())
        return;
    const uint32_t cPlayer = PlayerId();
    if (!cPlayer)
        return;
    for (BodyFrame& frame : aOwn.Ragdoll)
        frame.Key.Actor = cPlayer;
    // Moved by another player's states, not this game's physics: not taken back.
    std::erase_if(aOwn.Ragdoll, [this](const BodyFrame& acFrame) { return m_playedOwn.contains(acFrame.Key); });
    m_motions.Mark(aOwn.Ragdoll, aTick);
    if (!aOwn.Ragdoll.empty() && m_ragdollFrames++ == 0)
        spdlog::info("GuestBodies: this game's player's ragdoll moves ({} bodies awake)", aOwn.Ragdoll.size());
    // A bone another player holds is published as Stamp gives it: as that player's, which the host refuses.
    for (const BodyFrame& cFrame : aOwn.Ragdoll)
    {
        const auto cMine = m_authority.Touch(cFrame.Key, kMe, aTick);
        aStates.push_back(cMine ? BodyAuthority::Publish(*cMine, cFrame) : m_authority.Stamp(cFrame, kMe));
    }
    for (BodyPose& rest : aOwn.RagdollRested)
        rest.Key.Actor = cPlayer;
    // Asleep between another player's states is not its rest: that player's rest comes from the host.
    std::erase_if(aOwn.RagdollRested, [this](const BodyPose& acRest) {
        const auto cClaim = m_authority.Of(acRest.Key);
        return m_playedOwn.contains(acRest.Key) && cClaim.Player != BodyAuthority::kNobody && cClaim.Player != kMe && !cClaim.AtRest;
    });
    for (const BodyPose& rest : aOwn.RagdollRested)
    {
        // Numbers kept on rest so this game's next claim beats any retired host claim.
        m_playedOwn.erase(rest.Key);
        m_authority.Retire(rest.Key);
        m_stream.Forget(rest.Key);
        m_motions.Forget(rest.Key);
    }
    if (!aOwn.RagdollRested.empty())
        spdlog::info("GuestBodies: this game's player's ragdoll rests ({} bodies, {} updates moving)", aOwn.RagdollRested.size(),
                     std::exchange(m_ragdollFrames, 0));
    // Its rest is its record part: every other game, and every later spawn, gets it.
    m_world.ctx().at<BodyService>().DeclareRagdolls(aTick, aOwn.RagdollRested, aOwn.Ragdoll);
}

IGuestEngine::SessionOf_t GuestBodies::CopySessions() const noexcept
{
    return [this](uint32_t aFormId) -> uint32_t {
        const auto cEntity = m_world.GetActorIndex().ByForm<RemoteComponent>(aFormId);
        return cEntity == entt::null ? 0 : m_world.get<RemoteComponent>(cEntity).Id;
    };
}

uint32_t GuestBodies::PlayerId() const noexcept
{
    const auto cEntity = m_world.GetActorIndex().ByForm<LocalComponent>(0x14);
    return cEntity == entt::null ? 0 : m_world.get<LocalComponent>(cEntity).Id;
}
