#include <Messages/ArrivalMessages.h>
#include <Messages/PartyToolsMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <join/Visits.h>
#include <join/rules/Arrival.h>
#include <join/rules/Capture.h>
#include <join/rules/JoinFailure.h>
#include <join/rules/Personal.h>
#include <join/rules/PortableForm.h>
#include <join/rules/Progress.h>
#include <join/rules/Restore.h>
#include <utility>

namespace Coop
{
PartyRecords::Progress::Progress(CharacterId aCharacter, uint64_t aThrough, uint64_t aAccount,
                                 std::optional<CharacterSheet> aSheet)
    : character(aCharacter), receivedThrough(aThrough), account(aAccount)
{
    SetSheet(std::move(aSheet));
}

void PartyRecords::Progress::SetSheet(std::optional<CharacterSheet> aSheet)
{
    if (sheet && aSheet)
        RetainMissingQuests(aSheet->personal.scripts, sheet->personal.scripts);
    if (!aSheet || aSheet->personal.counters.empty())
        counters.reset();
    else if (!counters || *counters != aSheet->personal.counters)
        counters = std::make_shared<const std::map<uint32_t, float>>(aSheet->personal.counters);
    sheet = std::move(aSheet);
}

void PartyRecords::Practice(PlayerId aPlayer, const SkillUpdates& aSkills)
{
    auto* progress = Find(m_roster.playing, aPlayer);
    if (!progress || !progress->sheet || !ValidPractice(aSkills))
        return;
    const auto& current = progress->sheet->skills;
    if (std::ranges::all_of(aSkills, [&](const auto& row) { return current[row.first].experience == row.second; }))
        return;
    m_published.reset();
    for (const auto& [index, xp] : aSkills)
        progress->sheet->skills[index].experience = xp;
}

bool PartyRecords::MiscStats(PlayerId aPlayer, const std::string& aBytes)
{
    auto* progress = Find(m_roster.playing, aPlayer);
    std::vector<uint32_t> unused;
    if (!progress || !progress->sheet || !PortableForm::InspectGlobal(kMiscStats, aBytes, unused))
        return false;
    auto& stats = progress->sheet->personal.globals[kMiscStats];
    if (stats != aBytes)
    {
        stats = aBytes;
        m_published.reset();
    }
    return true;
}

Personal::FieldResult PartyRecords::ScriptFields(PlayerId aPlayer, const ScriptUpdates& aUpdates, bool aSettled)
{
    auto* progress = Find(m_roster.playing, aPlayer);
    auto* rows = progress && progress->sheet ? &progress->sheet->personal.scripts : nullptr;
    const auto result = Personal::ApplyScriptFields(rows, aUpdates, progress != nullptr, aSettled);
    if (result == Personal::FieldResult::Updated)
        m_published.reset();
    return result;
}

Visitor* Visits::Reply(PlayerId aPlayer, const EntryStatus& aReply)
{
    auto* visitor = Find(visitors, aPlayer);
    if (!visitor)
        return nullptr;
    const auto reply = ReviewReply(visitor->status, visitor->path, visitor->offset, visitor->stream.Data.size(),
                                   !visitor->stream.Base.empty(), aReply);
    switch (reply.step)
    {
    case ReplyStep::Ignore:
        break;
    case ReplyStep::BeginTransfer:
        visitor->path = VisitPath::Following;
        if (reply.refusal)
            Leave(aPlayer, reply.refusal);
        break;
    case ReplyStep::RetryFull:
        visitor->held.clear();
        visitor->stream = {};
        visitor->offset = 0;
        visitor->since.reset();
        break;
    case ReplyStep::Loading:
        // Transfer starts a fresh wait on the host clock after this frame's replies.
        visitor->since.reset();
        break;
    case ReplyStep::Reject:
        Leave(aPlayer, aReply.phase);
        break;
    case ReplyStep::Admit:
        return visitor;
    }
    return nullptr;
}

void Visits::Ready(PlayerId aPlayer, Visitor& aVisitor)
{
    auto& roster = records.Edit();
    roster.offline.erase(aVisitor.selected.id);
    const auto& selected = aVisitor.selected;
    roster.playing[aPlayer] = {selected.id, selected.receivedThrough, selected.account,
                               std::move(aVisitor.selected.sheet)};
    aVisitor.status.phase = EntryPhase::Ready;
    m_out.SendTo(aPlayer, MessageFrom<NotifyEntry>(aVisitor.status));
    waiting.erase(aPlayer);
    visitors.erase(aPlayer);
}

CharacterPresence Visits::Presence(CharacterId aId) const
{
    return {
        std::ranges::any_of(waiting, [aId](const auto& a) { return a.second.id == aId; }),
        std::ranges::any_of(records.Read().playing, [aId](const auto& a) { return a.second.character == aId; }),
        std::ranges::any_of(visitors, [aId](const auto& a) { return a.second.selected.id == aId; })};
}

std::optional<Character> Visits::Preview(const Character& aCharacter) const
{
    const auto& roster = records.Read();
    return PreviewVisitor(aCharacter, Presence(aCharacter.id), Find(roster.offline, aCharacter.id), roster.story,
                          roster.rewards);
}

CharacterRoster Visits::Following() const
{
    CharacterRoster guests = waiting;
    for (const auto& [player, visitor] : visitors)
    {
        if (KeepFollower(visitor.path, visitor.status.phase, guests.contains(player)))
            guests.try_emplace(player, visitor.selected);
    }
    return guests;
}

std::vector<ReservedActor> Visits::Reservations() const
{
    std::vector<ReservedActor> seats;
    for (const auto& [_, choice] : waiting)
        seats.push_back({choice.body.actor, true});
    for (const auto& [_, visitor] : visitors)
        seats.push_back({visitor.selected.body.actor, false});
    return seats;
}

bool Visits::Wait(PlayerId aPlayer, const Character& aChoice)
{
    const auto reservation = ReserveActor(aChoice.body.actor, true, capture.has_value(), Reservations());
    if (reservation == Reservation::Reject || !m_session.Reserve(aPlayer, reservation == Reservation::Wait))
        return false;
    waiting.emplace(aPlayer, aChoice);
    return true;
}

bool Visits::Enter(PlayerId aPlayer, Character aSelected, uint64_t aNow)
{
    const auto reservation = ReserveActor(aSelected.body.actor, false, capture.has_value(), Reservations());
    if (reservation == Reservation::Reject || !m_session.Reserve(aPlayer, reservation == Reservation::Wait))
        return false;
    const SaveKey key{m_session.World(), m_out.NewAction()};
    capture = Capture{key, aNow};
    capture->guests.try_emplace(aPlayer);
    auto& visitor = visitors[aPlayer];
    visitor = {{key, EntryPhase::Waiting}, std::move(aSelected), aNow};
    m_out.SendTo(aPlayer, MessageFrom<NotifyEntry>(visitor.status));
    return true;
}

void Visits::Leave(PlayerId aPlayer, std::optional<EntryPhase> aRefusal)
{
    waiting.erase(aPlayer);
    m_held.erase(aPlayer);
    std::erase_if(m_upload.recipients, [aPlayer](const auto& aSeat) { return aSeat.player == aPlayer; });
    if (m_upload.recipients.empty())
        m_upload.stream = {};
    if (capture && capture->guests.erase(aPlayer) && capture->guests.empty())
        capture.reset();

    const auto pending = visitors.find(aPlayer);
    if (pending == visitors.end())
        return;
    // Keep the connection until the guest acknowledges the world that owns this refusal.
    const auto decision = RefuseVisit(pending->second.path, aRefusal);
    if (decision.defer && aRefusal)
    {
        pending->second.status.phase = *aRefusal;
        return;
    }
    // A disconnect can beat the guest's final load reply. Only the first removal owns the notice.
    const auto visitor = visitors.extract(pending);
    if (aRefusal)
        m_out.Reject(aPlayer, MessageFrom<NotifyEntry>({visitor.mapped().status.key, *aRefusal}));
    if (decision.alert)
    {
        const auto failure = aRefusal ? EntryFailure(*aRefusal, {}) : DescribeFailure(JoinReason::LostConnection);
        m_out.SendTo(m_session.Local(), MessageFrom<NotifyChatLine>({{}, HostRefusalNotice(failure)}));
    }
}

void Visits::Abort(EntryPhase aReason)
{
    auto batch = std::exchange(capture, {});
    if (!batch)
        return;
    for (const auto& [player, _] : batch->guests)
        Leave(player, aReason);
}

void Visits::Offer(PlayerId aPlayer, const SaveHeldRequest& aOffer)
{
    auto* visitor = Find(visitors, aPlayer);
    const auto phase = visitor ? std::optional{visitor->status.phase} : std::nullopt;
    const auto action = AcceptOffer(Playing(aPlayer), phase, aOffer.Saves);
    if (action == HeldOffer::Playing)
        m_held[aPlayer] = aOffer.Saves;
    else if (action == HeldOffer::Visitor && visitor)
        visitor->held = aOffer.Saves;
}

bool Visits::Start(PlayerId aPlayer, Visitor& aVisitor)
{
    const auto base = m_library.Base(aVisitor.target.world->Id, aVisitor.held);
    auto stream = PrepareImage(aVisitor.target, base);
    if (!stream)
        return false;
    aVisitor.stream = std::move(*stream);
    if (aVisitor.status.phase == EntryPhase::Waiting)
    {
        aVisitor.status.phase = EntryPhase::Transfer;
        aVisitor.status.digest = aVisitor.stream.Save;
        m_out.SendTo(aPlayer, MessageFrom<NotifyEntry>(aVisitor.status));
    }
    return aVisitor.status.digest == aVisitor.stream.Save;
}

void Visits::Transfer(uint64_t aNow)
{
    std::vector<PlayerId> expired, failed;
    for (auto& [player, visitor] : visitors)
    {
        if (!visitor.since)
            visitor.since = aNow;
        auto step = NextTransfer(visitor.path, visitor.target.world != nullptr, *visitor.since, aNow, visitor.offset,
                                 visitor.stream.Data.size());
        if (step == VisitTransfer::Start)
        {
            const auto started = Start(player, visitor);
            step = NextTransfer(visitor.path, visitor.target.world != nullptr, *visitor.since, aNow, visitor.offset,
                                visitor.stream.Data.size(), started);
        }
        if (step == VisitTransfer::Timeout)
            expired.push_back(player);
        if (step == VisitTransfer::Failed)
            failed.push_back(player);
        if (step != VisitTransfer::Send)
            continue;
        const auto chunk = visitor.stream.Piece(visitor.offset, false);
        visitor.offset += chunk.Data.size();
        m_out.SendTo(player, chunk);
    }
    for (const auto player : expired)
        Leave(player, EntryPhase::TimedOut);
    for (const auto player : failed)
        Leave(player, EntryPhase::Failed);
}

void Visits::Stage(SharedImage aImage)
{
    if (const auto failure = StageCapture(aImage != nullptr, capture.has_value()))
        return Abort(*failure);
    if (!capture)
        return;
    const auto completed = std::move(capture->guests);
    capture.reset();
    for (const auto& [player, projection] : completed)
    {
        if (const auto failure = CheckSnapshot(projection))
            Leave(player, failure);
        else
            visitors.at(player).target = {aImage, WriteRecords(projection)};
    }
    m_library.Keep(std::move(aImage));
}

std::optional<SharedImage> Visits::Distribution() const
{
    const auto& playing = records.Read().playing;
    if (!ShareWithGuests(playing.size()))
        return std::nullopt;
    SaveAudience audience{m_library.Held()};
    for (const auto& [player, _] : playing)
        audience.Consider(player, m_session.Local(), Find(m_held, player));
    return audience.offered ? m_library.Base({}, audience.common) : SharedImage{};
}

void Visits::Distribute(PreparedWorld aSave)
{
    const auto plan = PlanUpload(aSave.image ? &aSave.image->Id : nullptr, !m_upload.stream.Data.empty(),
                                  !aSave.stream.Data.empty(), aSave.stream.Save);
    if (!plan.replace)
        return;
    if (plan.supersede)
        ++m_superseded;
    m_upload = {};
    m_library.Keep(aSave.image);
    if (!plan.send)
        return;
    for (const auto& [player, _] : records.Read().playing)
    {
        if (NeedsUpload(player, m_session.Local(), Find(m_held, player), aSave.stream.Base, aSave.stream.Save))
            m_upload.recipients.push_back({player});
    }
    if (!m_upload.recipients.empty())
        m_upload.stream = std::move(aSave.stream);
}

void Visits::AdvanceBackground(uint64_t aNow, const std::function<bool(PlayerId)>& aCanSend)
{
    auto& send = m_upload;
    auto tick = ScheduleUpload(aNow, m_nextPiece, send.recipients.size());
    m_nextPiece = tick.next;
    for (auto left = tick.turns; left && tick.pieces; --left)
    {
        auto seat = send.recipients.front();
        send.recipients.pop_front();
        const bool playing = Playing(seat.player);
        const auto turn = DecideUploadTurn(playing, !aCanSend || (playing && aCanSend(seat.player)));
        if (turn == UploadTurn::Skip)
            continue;
        if (turn == UploadTurn::Defer)
        {
            ++m_deferred;
            send.recipients.push_back(seat);
            continue;
        }
        const auto chunk = send.stream.Piece(seat.offset, true);
        seat.offset += chunk.Data.size();
        m_out.SendTo(seat.player, chunk);
        if (seat.offset < send.stream.Data.size())
            send.recipients.push_back(seat);
        --tick.pieces;
    }
    if (send.recipients.empty())
        send.stream = {};
}

void Visits::PickUp(const std::vector<FilePickup>& aFiles, uint64_t aNow)
{
    auto& batch = capture;
    if (!batch)
        return;
    if (!batch->since)
        batch->since = aNow;
    for (const auto& result : aFiles)
    {
        const auto action = CheckPickup(batch->key, batch->records, result);
        if (action == FileResult::Abort)
            return Abort(EntryPhase::Failed);
        if (action == FileResult::Stage && result.files)
            return Stage(ShareWorld(*result.files));
    }
    if (const auto failure = CaptureExpiry(batch->since, aNow))
        Abort(*failure);
}
} // namespace Coop
