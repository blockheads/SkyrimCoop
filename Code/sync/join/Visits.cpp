#include <Messages/ArrivalMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <join/Visits.h>
#include <join/rules/Arrival.h>
#include <join/rules/Progress.h>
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
    if (!aSheet || aSheet->personal.counters.empty())
        counters.reset();
    else if (!counters || *counters != aSheet->personal.counters)
        counters = std::make_shared<const std::map<uint32_t, float>>(aSheet->personal.counters);
    sheet = std::move(aSheet);
}

void PartyRecords::Practice(PlayerId aPlayer, const SkillUpdates& aSkills)
{
    const auto* progress = Find(Read().playing, aPlayer);
    if (!progress || !progress->sheet || !ValidPractice(aSkills))
        return;
    const auto& current = progress->sheet->skills;
    if (std::ranges::all_of(aSkills, [&](const auto& row) { return current[row.first].experience == row.second; }))
        return;
    auto& destination = Edit().playing.at(aPlayer).sheet;
    if (!destination)
        return;
    for (const auto& [index, xp] : aSkills)
        destination->skills[index].experience = xp;
}

Visitor* Visits::Reply(PlayerId aPlayer, const EntryStatus& aReply)
{
    auto* visitor = Find(visitors, aPlayer);
    if (!visitor)
        return nullptr;
    switch (DecideReply(visitor->status, visitor->awaitingWorld, visitor->offset, visitor->stream.Data.size(), aReply))
    {
    case ReplyStep::Ignore:
        break;
    case ReplyStep::BeginTransfer:
        visitor->awaitingWorld = false;
        if (visitor->status.phase != EntryPhase::Waiting)
            Reject(aPlayer, visitor->status.phase);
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
    // A new-world refusal sent alongside the old-world Reload would be discarded by the
    // recipient's current drain. Wait for its first reply on the replacement connection.
    if (auto* pending = Find(visitors, aPlayer); pending && pending->awaitingWorld && aReason != EntryPhase::TimedOut)
    {
        pending->status.phase = aReason;
        return;
    }
    const auto visitor = visitors.extract(aPlayer);
    if (visitor.empty())
        return;
    m_out.Reject(aPlayer, MessageFrom<NotifyEntry>({visitor.mapped().status.key, aReason}));
}

void Visits::Transfer(uint64_t aNow)
{
    std::vector<PlayerId> expired;
    for (auto& [player, visitor] : visitors)
    {
        if (!visitor.since)
            visitor.since = aNow;
        if (Expired(*visitor.since, aNow))
        {
            expired.push_back(player);
            continue;
        }
        if (visitor.awaitingWorld || visitor.offset == visitor.stream.Data.size())
            continue;
        if (!visitor.offset)
        {
            visitor.status.phase = EntryPhase::Transfer;
            visitor.status.digest = visitor.stream.Save;
            m_out.SendTo(player, MessageFrom<NotifyEntry>(visitor.status));
        }
        const auto chunk = visitor.stream.Piece(visitor.offset, false);
        visitor.offset += chunk.Data.size();
        m_out.SendTo(player, chunk);
    }
    for (const auto player : expired)
        Reject(player, EntryPhase::TimedOut);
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
        const auto& files = *result.files;
        const auto completed = std::move(batch->guests);
        batch.reset();
        saving = SaveResult::Saved;
        for (const auto& [player, projection] : completed)
        {
            if (auto image = PrepareImage(files, projection))
                visitors.at(player).stream = std::move(*image);
            else
            {
                saving = SaveResult::Failed;
                Reject(player, EntryPhase::Failed);
            }
        }
    }
    if (batch && batch->since && Expired(*batch->since, aNow))
        Abort(SaveResult::TimedOut, EntryPhase::TimedOut);
}
} // namespace Coop
