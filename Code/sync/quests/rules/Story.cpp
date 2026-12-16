#include <algorithm>
#include <bit>
#include <quests/rules/Story.h>

namespace Coop
{
namespace
{
bool Fits(StoryField aField, StoryMember aMember)
{
    if (aField == StoryField::Integer)
        return aMember.kind == StoryKind::Number;
    if (aMember.kind == StoryKind::Empty)
        return !aMember.value;
    if (aMember.kind == StoryKind::Player)
        return aField == StoryField::Handle && !aMember.value;
    if (!aMember.value || aMember.value >= 0xff000000 || aMember.value == 0x14)
        return false;
    return aField == StoryField::Handle ? aMember.kind == StoryKind::Reference : aMember.kind == StoryKind::Form;
}
} // namespace

bool OwnsDeed(PlayerId aSender, const ActorFacts& aPlayer, const StoryDeed& aDeed)
{
    return aPlayer.player && aPlayer.alive && aPlayer.owner == aSender && aPlayer.body == aDeed.player &&
           aDeed.type && aDeed.members.size() <= 6;
}

DeedStep DecideDeed(const StoryDeed& aDeed, const ScriptMember* apMember, const Representation* apActor,
                    uint64_t aElapsedMs)
{
    if (!apMember || apMember->body != aDeed.player || !apMember->alive)
        return DeedStep::Discard;
    // Arrival can precede the host's first usable copy. A ready copy wins even on the last frame.
    if (apMember->copy && apMember->handle && apActor && apActor->ready && apActor->binding == apMember->copy)
        return DeedStep::Raise;
    return aElapsedMs < 5000 ? DeedStep::Wait : DeedStep::Discard;
}

bool FitsStory(const StorySchema& aSchema, const StoryDeed& aDeed)
{
    if (!aSchema.type || aSchema.type != aDeed.type || aSchema.fields.size() != aDeed.members.size() ||
        aSchema.fields.size() > 6 || !aSchema.Forwardable())
        return false;
    if (aSchema.source == StorySource::Arrival &&
        (aDeed.members.size() != 3 || aDeed.members.front().kind != StoryKind::Player))
        return false;
    for (size_t i = 0; i < aSchema.fields.size(); ++i)
        if (aSchema.fields[i] > StoryField::Keyword || !Fits(aSchema.fields[i], aDeed.members[i]))
            return false;
    return true;
}

std::optional<StoryDeed> DescribeStory(const ObservedStory& aEvent, ActorLife aLocal,
                                       const std::array<StoryReference, 6>& aReferences)
{
    if (aEvent.schema.fields.size() > aReferences.size())
        return {};
    StoryDeed deed{aLocal, aEvent.schema.type};
    for (size_t i = 0; i < aEvent.schema.fields.size(); ++i)
    {
        const auto value = aEvent.values[i];
        auto& member = deed.members.emplace_back();
        if (aEvent.schema.fields[i] == StoryField::Integer)
            member = {StoryKind::Number, value};
        else if (value && aEvent.schema.fields[i] == StoryField::Handle)
        {
            const auto ref = aReferences[i];
            if (ref.form == 0x14)
                member.kind = StoryKind::Player;
            else if (!ref.form || ref.actor)
                return {}; // Unresolved handle, or another actor's game already owns the event.
            else if (ref.form < 0xff000000)
                member = {StoryKind::Reference, ref.form};
        }
        else if (value && value < 0xff000000)
            member = {StoryKind::Form, value};
    }
    if (!FitsStory(aEvent.schema, deed))
        return {};
    return deed;
}

std::optional<StoryBuffer> PackStory(std::span<const StoryField> aFields, std::span<const uint64_t> aValues)
{
    if (aFields.size() > 6 || aFields.size() != aValues.size())
        return {};
    std::array<uint8_t, sizeof(StoryBuffer)> bytes{};
    size_t offset{};
    const auto put = [&](auto value) {
        const auto data = std::bit_cast<std::array<uint8_t, sizeof(value)>>(value);
        std::ranges::copy(data, std::span(bytes).subspan(offset).begin());
        offset += sizeof(value);
    };
    for (size_t i = 0; i < aFields.size(); ++i)
    {
        if (aFields[i] > StoryField::Keyword)
            return {};
        if (aFields[i] == StoryField::Handle || aFields[i] == StoryField::Integer)
        {
            if (aValues[i] > UINT32_MAX)
                return {};
            put(static_cast<uint32_t>(aValues[i]));
        }
        else
        {
            offset = (offset + 7) & ~size_t{7};
            put(aValues[i]);
        }
    }
    return std::bit_cast<StoryBuffer>(bytes);
}

StoryChoice DecideVisit(const ScriptView& aView, StoryVisit aVisit, uint32_t aLocalHandle,
                         const StoryTicket* apTicket)
{
    if (aView.local != aView.host)
        return {};
    const auto member = std::ranges::find_if(aView.party, [&](const ScriptMember& entry) {
        if (apTicket)
            return entry.player == apTicket->player && entry.body == apTicket->body && entry.handle == apTicket->handle;
        return aVisit.character && aVisit.character == (entry.player == aView.local ? aLocalHandle : entry.handle);
    });
    if (member == aView.party.end())
        return {!apTicket}; // Never roll a departed guest's event for the host.
    if (member->player == aView.local)
        return {true};
    if (!member->copy || !member->alive)
        return {};
    if (!apTicket && aVisit.source == StorySource::Arrival)
        return {}; // The owner's arrival comes separately from movement of the host's copy.
    return {true, ScriptCause{aView.world, {{}, {}, member->player, member->body}}};
}

bool PartyLocations::Enter(PlayerId aPlayer, uint32_t aLocation)
{
    const bool first = !aLocation || std::ranges::none_of(occupied, [=](const auto& entry) {
        return entry.second == aLocation;
    });
    if (aLocation)
        occupied[aPlayer] = aLocation;
    else
        occupied.erase(aPlayer);
    return first;
}

bool StorySchema::Forwardable() const
{
    return source != StorySource::QuestStart && source != StorySource::Kill;
}

bool QueueGuestStory(bool aHost, bool aReplaying)
{
    return !aHost && !aReplaying;
}

std::optional<ActorLife> DeedAuthor(std::span<const ScriptMember> aParty)
{
    if (aParty.empty())
        return {};
    return aParty.front().body;
}

bool SubmitDeed(ActorLife aLocal, ActorLife aPlayer, const ObservedStory& aEvent)
{
    return aPlayer == aLocal && aEvent.schema.fields.size() <= aEvent.values.size();
}

bool AcceptDeed(PlayerId aHost, PlayerId aSender, const ActorFacts& aPlayer, const StoryDeed& aDeed)
{
    return aSender != aHost && OwnsDeed(aSender, aPlayer, aDeed);
}

DeedStep RaiseStory(const StoryDeed& aDeed, const std::optional<StorySchema>& aSchema)
{
    // One native attempt. A missing event id cannot prove that Skyrim did nothing.
    return aSchema && FitsStory(*aSchema, aDeed) ? DeedStep::Raise : DeedStep::Discard;
}

VisitUpdate BeginVisit(bool aHost, const ScriptView* apView, StoryVisit aVisit, uint32_t aLocal,
                       const StoryTicket* apTicket, const PartyLocations& aLocations)
{
    if (!aHost || !apView)
        return {{aHost}};
    VisitUpdate plan{DecideVisit(*apView, aVisit, aLocal, apTicket)};
    if (!plan.choice.process || aVisit.source != StorySource::Arrival || (apTicket && apTicket->visited))
        return plan;
    // A non-player's location change is ordinary world work.
    if (!apTicket && (!aLocal || aVisit.character != aLocal))
        return plan;
    plan.locations = aLocations;
    std::erase_if(plan.locations->occupied, [apView](const auto& at) { return !apView->Member(at.first); });
    if (!plan.locations->Enter(apTicket ? apTicket->player : apView->local, aVisit.location))
        plan.choice = {};
    else if (apTicket)
        plan.remember = StoryTicket{apTicket->player, apTicket->body, apTicket->handle, true};
    else if (const auto* local = apView->Member(apView->local))
        plan.remember = StoryTicket{local->player, local->body, local->handle, true};
    return plan;
}
} // namespace Coop
