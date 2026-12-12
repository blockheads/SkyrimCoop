#include <Messages/ArrivalMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <join/Visits.h>
#include <join/rules/Arrival.h>

namespace Coop
{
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
    offline.erase(aVisitor.selected.id);
    const auto& selected = aVisitor.selected;
    playing[aPlayer] = {selected.id, selected.receivedThrough, selected.account, std::move(aVisitor.selected.sheet)};
    aVisitor.status.phase = EntryPhase::Ready;
    m_out.SendTo(aPlayer, MessageFrom<NotifyEntry>(aVisitor.status));
    visitors.erase(aPlayer);
}

bool Visits::Present(CharacterId aId) const
{
    return std::ranges::any_of(playing, [aId](const auto& a) { return a.second.character == aId; }) ||
           std::ranges::any_of(visitors, [aId](const auto& a) { return a.second.selected.id == aId; });
}

std::optional<Character> Visits::Preview(const Character& aCharacter) const
{
    if (Present(aCharacter.id))
        return {};
    return ResolveCharacter(aCharacter, Find(offline, aCharacter.id), story, rewards, CharacterSource::Joining);
}

bool Visits::Enter(PlayerId aPlayer, Character aSelected, uint64_t aNow)
{
    if (capture ||
        std::ranges::any_of(visitors,
                            [&](const auto& a) { return a.second.selected.body.actor == aSelected.body.actor; }) ||
        !m_session.Reserve(aPlayer))
        return false;
    const SaveKey key{m_session.World(), m_out.NewAction()};
    capture = Capture{key, aPlayer, aNow};
    saving = SaveResult::Waiting;
    auto& visitor = visitors[aPlayer];
    visitor = {{key, EntryPhase::Waiting}, std::move(aSelected), aNow};
    m_out.SendTo(aPlayer, MessageFrom<NotifyEntry>(visitor.status));
    return true;
}

void Visits::Reject(PlayerId aPlayer, EntryPhase aReason)
{
    if (capture && capture->recipient == aPlayer)
        capture.reset();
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
        if (Expired(visitor.since, aNow))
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
    for (const auto& result : aFiles)
    {
        if (!batch || saving != SaveResult::Writing || result.key != batch->key)
            continue;
        const auto player = batch->recipient;
        if (!result.files)
        {
            saving = SaveResult::Failed;
            return Reject(player, EntryPhase::Failed);
        }
        if (!MatchesPickup(batch->key, result, batch->records))
            continue;
        if (batch->projection)
        {
            auto image = PrepareImage(*result.files, *batch->projection);
            if (!image)
            {
                saving = SaveResult::Failed;
                return Reject(player, EntryPhase::Failed);
            }
            visitors.at(player).stream = std::move(*image);
        }
        batch.reset();
        saving = SaveResult::Saved;
    }
    if (batch && Expired(batch->since, aNow))
    {
        saving = SaveResult::TimedOut;
        Reject(batch->recipient, EntryPhase::TimedOut);
    }
}
} // namespace Coop
