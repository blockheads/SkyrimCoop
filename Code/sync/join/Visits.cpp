#include <Messages/ArrivalMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <join/Visits.h>
#include <join/rules/Arrival.h>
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
    if (!progress)
        return Personal::FieldResult::Invalid;
    auto* rows = aSettled && progress->sheet ? &progress->sheet->personal.scripts : nullptr;
    const auto result = Personal::ApplyScriptFields(rows, aUpdates);
    if (result == Personal::FieldResult::Updated)
        m_published.reset();
    return result;
}

Visitor* Visits::Reply(PlayerId aPlayer, const EntryStatus& aReply)
{
    auto* visitor = Find(visitors, aPlayer);
    if (!visitor)
        return nullptr;
    const bool awaiting = visitor->path == VisitPath::AwaitingWorld;
    switch (DecideReply(visitor->status, awaiting, visitor->offset, visitor->stream.Data.size(), aReply))
    {
    case ReplyStep::Ignore:
        break;
    case ReplyStep::BeginTransfer:
        visitor->path = VisitPath::Following;
        if (visitor->status.phase != EntryPhase::Waiting)
            Reject(aPlayer, visitor->status.phase);
        break;
    case ReplyStep::RetryFull:
        // A retry is possible once, only after the whole difference went out for this key and digest.
        if (!visitor->stream.Base.empty())
        {
            visitor->held.clear();
            visitor->stream = {};
            visitor->offset = 0;
            visitor->since.reset();
        }
        break;
    case ReplyStep::Loading:
        // Transfer starts a fresh wait on the host clock after this frame's replies.
        visitor->since.reset();
        break;
    case ReplyStep::Reject:
        Reject(aPlayer, aReply.phase);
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

bool Visits::Present(CharacterId aId) const
{
    return std::ranges::any_of(waiting, [aId](const auto& a) { return a.second.id == aId; }) ||
           std::ranges::any_of(records.Read().playing, [aId](const auto& a) { return a.second.character == aId; }) ||
           std::ranges::any_of(visitors, [aId](const auto& a) { return a.second.selected.id == aId; });
}

std::optional<Character> Visits::Preview(const Character& aCharacter) const
{
    if (Present(aCharacter.id))
        return {};
    const auto& roster = records.Read();
    return ResolveCharacter(aCharacter, Find(roster.offline, aCharacter.id), roster.story, roster.rewards,
                            CharacterSource::Joining);
}

CharacterRoster Visits::Following() const
{
    CharacterRoster guests = waiting;
    for (const auto& [player, visitor] : visitors)
    {
        if (visitor.path == VisitPath::Joining)
            continue;
        if (visitor.status.phase == EntryPhase::Waiting || visitor.status.phase == EntryPhase::Transfer)
            guests.try_emplace(player, visitor.selected);
    }
    return guests;
}

bool Visits::Wait(PlayerId aPlayer, const Character& aChoice)
{
    if (std::ranges::any_of(waiting, [&](const auto& a) { return a.second.body.actor == aChoice.body.actor; }) ||
        std::ranges::any_of(visitors, [&](const auto& a) { return a.second.selected.body.actor == aChoice.body.actor; }) ||
        !m_session.Reserve(aPlayer, true))
        return false;
    waiting.emplace(aPlayer, aChoice);
    return true;
}

bool Visits::Enter(PlayerId aPlayer, Character aSelected, uint64_t aNow)
{
    if (capture ||
        std::ranges::any_of(visitors,
                            [&](const auto& a) { return a.second.selected.body.actor == aSelected.body.actor; }) ||
        !m_session.Reserve(aPlayer))
        return false;
    const SaveKey key{m_session.World(), m_out.NewAction()};
    capture = Capture{key, aNow};
    capture->guests.try_emplace(aPlayer);
    saving = SaveResult::Waiting;
    auto& visitor = visitors[aPlayer];
    visitor = {{key, EntryPhase::Waiting}, std::move(aSelected), aNow};
    m_out.SendTo(aPlayer, MessageFrom<NotifyEntry>(visitor.status));
    return true;
}

void Visits::Cancel(PlayerId aPlayer)
{
    waiting.erase(aPlayer);
    m_held.erase(aPlayer);
    std::erase_if(m_upload.recipients, [aPlayer](const auto& aSeat) { return aSeat.player == aPlayer; });
    if (m_upload.recipients.empty())
        m_upload.stream = {};
    if (capture && capture->guests.erase(aPlayer) && capture->guests.empty())
    {
        capture.reset();
        saving = SaveResult::Failed;
    }
}

void Visits::Abort(SaveResult aResult, EntryPhase aReason)
{
    auto batch = std::exchange(capture, {});
    saving = aResult;
    if (!batch)
        return;
    for (const auto& [player, _] : batch->guests)
        Reject(player, aReason);
}

void Visits::Reject(PlayerId aPlayer, EntryPhase aReason)
{
    Cancel(aPlayer);
    // Keep the connection until the guest acknowledges the world that owns this refusal.
    if (auto* pending = Find(visitors, aPlayer);
        pending && pending->path == VisitPath::AwaitingWorld && aReason != EntryPhase::TimedOut)
    {
        pending->status.phase = aReason;
        return;
    }
    const auto visitor = visitors.extract(aPlayer);
    if (visitor.empty())
        return;
    m_out.Reject(aPlayer, MessageFrom<NotifyEntry>({visitor.mapped().status.key, aReason}));
}

void Visits::Offer(PlayerId aPlayer, const SaveHeldRequest& aOffer)
{
    // Digests are binary SHA-256, not hex. Only an exact match on this host can select a base.
    if (std::ranges::any_of(aOffer.Saves, [](const auto& id) { return id.size() != 32; }))
        return;
    if (Playing(aPlayer))
        m_held[aPlayer] = aOffer.Saves;
    else if (auto* visitor = Find(visitors, aPlayer); visitor && visitor->status.phase == EntryPhase::Waiting)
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
        if (Expired(*visitor.since, aNow))
        {
            expired.push_back(player);
            continue;
        }
        if (visitor.path == VisitPath::AwaitingWorld || !visitor.target.world)
            continue;
        if (visitor.stream.Data.empty() && !Start(player, visitor))
        {
            failed.push_back(player);
            continue;
        }
        if (visitor.offset == visitor.stream.Data.size())
            continue;
        const auto chunk = visitor.stream.Piece(visitor.offset, false);
        visitor.offset += chunk.Data.size();
        m_out.SendTo(player, chunk);
    }
    for (const auto player : expired)
        Reject(player, EntryPhase::TimedOut);
    for (const auto player : failed)
        Reject(player, EntryPhase::Failed);
}

void Visits::Stage(SharedImage aImage)
{
    if (!aImage || !capture)
        return Abort(SaveResult::Failed, EntryPhase::Failed);
    const auto completed = std::move(capture->guests);
    capture.reset();
    saving = SaveResult::Saved;
    for (const auto& [player, projection] : completed)
    {
        if (ValidSave(projection))
            visitors.at(player).target = {aImage, WriteRecords(projection)};
        else
        {
            saving = SaveResult::Failed;
            Reject(player, EntryPhase::Failed);
        }
    }
    m_library.Keep(std::move(aImage));
}

std::optional<SharedImage> Visits::Distribution() const
{
    const auto& playing = records.Read().playing;
    if (playing.size() <= 1)
        return std::nullopt;
    // A newcomer who has yet to offer a base can join the next upload without slowing this one.
    bool offered = false;
    auto common = m_library.Held();
    for (const auto& [player, _] : playing)
    {
        if (player == m_session.Local())
            continue;
        const auto* held = Find(m_held, player);
        if (!held)
            continue;
        offered = true;
        std::erase_if(common, [&](const auto& id) { return std::ranges::find(*held, id) == held->end(); });
    }
    return offered ? m_library.Base({}, common) : SharedImage{};
}

void Visits::Distribute(PreparedWorld aSave)
{
    if (!aSave.image)
        return;
    if (!m_upload.stream.Data.empty())
        ++m_superseded;
    m_upload = {};
    m_library.Keep(aSave.image);
    if (aSave.stream.Data.empty() || aSave.stream.Save != aSave.image->Id)
        return;
    for (const auto& [player, _] : records.Read().playing)
    {
        if (player == m_session.Local())
            continue;
        const auto* held = Find(m_held, player);
        // A guest who joined during compression may lack the chosen base. The next reload can repair it.
        if (!aSave.stream.Base.empty() && (!held || std::ranges::find(*held, aSave.stream.Base) == held->end()))
            continue;
        if (!held || std::ranges::find(*held, aSave.stream.Save) == held->end())
            m_upload.recipients.push_back({player});
    }
    if (!m_upload.recipients.empty())
        m_upload.stream = std::move(aSave.stream);
}

void Visits::AdvanceBackground(uint64_t aNow, const std::function<bool(PlayerId)>& aCanSend)
{
    auto& send = m_upload;
    if (send.recipients.empty() || aNow < m_nextPiece)
        return;
    // One 32 KiB piece across the party per tick. A busy guest keeps its offset and yields its turn.
    m_nextPiece = aNow + 125;
    for (auto left = send.recipients.size(); left; --left)
    {
        auto seat = send.recipients.front();
        send.recipients.pop_front();
        if (!Playing(seat.player))
            continue;
        if (aCanSend && !aCanSend(seat.player))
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
        break;
    }
    if (send.recipients.empty())
        send.stream = {};
}

void Visits::PickUp(const std::vector<FilePickup>& aFiles, uint64_t aNow)
{
    auto& batch = capture;
    if (batch && !batch->since)
        batch->since = aNow;
    for (const auto& result : aFiles)
    {
        if (!batch || saving != SaveResult::Writing || result.key != batch->key)
            continue;
        if (!result.files)
            return Abort(SaveResult::Failed, EntryPhase::Failed);
        if (!MatchesPickup(batch->key, result, batch->records))
            continue;
        if (batch->guests.empty())
        {
            // This is a private capture. Only an ordinary completed save goes through Distribute.
            saving = SaveResult::Saved;
            batch.reset();
        }
        else
            Stage(ShareWorld(*result.files));
    }
    if (batch && batch->since && Expired(*batch->since, aNow))
        Abort(SaveResult::TimedOut, EntryPhase::TimedOut);
}
} // namespace Coop
