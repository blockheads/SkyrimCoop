#include <algorithm>
#include <cmath>
#include <limits>
#include <scripts/SpatialTypes.h>
#include <scripts/rules/Invocation.h>

namespace Coop
{
SpatialQuestion SpatialQuestion::Condition(uint16_t aFunction)
{
    switch (aFunction)
    {
    case 1: // GetDistance
        return {SpatialTest::Distance, true};
    case 27: // GetLineOfSight
        return {SpatialTest::Sight, true};
    case 32:  // GetInSameCell
    case 603: // IsInSameCurrentLocAsRef
    case 604: // IsInSameCurrentLocAsRefAlias (resolved by 21660)
    case 639: // GetWithinDistance
        return {SpatialTest::Place, true};
    case 67:  // GetInCell
    case 230: // GetInCellParam
    case 310: // GetInWorldspace
        return {SpatialTest::Place, false, true};
    case 300: // IsInInterior
    case 325: // GetWithinPackageLocation
    case 359: // GetInCurrentLoc
    case 360: // GetInCurrentLocAlias
    case 444: // GetInCurrentLocFormList
    case 445: // GetInZone
    case 562: // LocationHasKeyword
        return {SpatialTest::Place};
    default:
        return {};
    }
}

bool SpatialQuestion::Solo(const ScriptView& aView)
{
    return aView.party.size() == 1 && aView.party.front().player == aView.local && aView.party.front().alive;
}

bool SpatialQuestion::Party(const ScriptCause& aCause)
{
    return !aCause.personal && (aCause.timer || aCause.line.player == PlayerId{});
}

const ScriptMember* SpatialQuestion::Player(const ScriptView& aView, uint32_t aForm)
{
    return ScriptPlayer(aView, aForm);
}

bool SpatialQuestion::Includes(const ScriptMember& aPlayer, ActorLife aOnly)
{
    return aOnly == ActorLife{} ? aPlayer.alive : aPlayer.body == aOnly;
}

std::optional<ScriptCause> SpatialQuestion::Event(const ScriptView& aView, uint32_t aLocalHandle,
                                                 std::span<const uint32_t> aReferences)
{
    const ScriptMember* player{};
    for (const auto ref : aReferences)
        if (ref)
            for (const auto& member : aView.party)
                if (ref == (member.player == aView.local ? aLocalHandle : member.handle))
                {
                    if (player && player != &member)
                        return {}; // An ambiguous pair needs an explicit doer from the sender.
                    player = &member;
                }
    if (player)
        return ScriptCause{aView.world, {{}, {}, player->player, player->body}};
    return {};
}

bool ScriptQuestion::Recognizes(NativeTask aTask)
{
    return aTask == NativeTask::Distance || aTask == NativeTask::Sight || aTask == NativeTask::Interior ||
           aTask == NativeTask::Location || aTask == NativeTask::CurrentLocation ||
           aTask == NativeTask::ParentCell || aTask == NativeTask::WorldSpace;
}

ScriptQuestion ScriptQuestion::Ask(const ScriptView& aView, const ScriptCause& aCause, NativeTask aTask,
                                   uint32_t aSelf, uint32_t aOther)
{
    if (!Recognizes(aTask) || aView.host != aView.local || aCause.world != aView.world || aCause.personal ||
        SpatialQuestion::Solo(aView))
        return {};
    const auto* subject = ScriptPlayer(aView, aSelf);
    const bool pair = aTask == NativeTask::Distance || aTask == NativeTask::Sight;
    const auto* other = pair ? ScriptPlayer(aView, aOther) : nullptr;
    const bool party = SpatialQuestion::Party(aCause);
    if (aTask == NativeTask::Sight && subject)
    {
        // A player looking at another player has an explicit viewer, even on a timer.
        if (party && !other)
            return {SpatialTest::Sight, true};
        const auto* viewer = aSelf == 0x14 ? Addressed(aView, aCause) : subject;
        return viewer && viewer->player != aView.local ? ScriptQuestion{SpatialTest::Sight, true, viewer->body}
                                                      : ScriptQuestion{};
    }
    if (!party || (!subject && !other) || (subject && other))
        return {}; // Aggregate only a single player operand.
    if (pair)
        return {aTask == NativeTask::Distance ? SpatialTest::Distance : SpatialTest::Sight, subject != nullptr};
    return {SpatialTest::Place, true};
}

ActorLife ScriptQuestion::Registration(const ScriptView& aView, uint64_t aOwner)
{
    // Personal effects and scripts attached to a player's own body keep their owner.
    if ((aOwner >> 32) == 0xffff || (aOwner >> 48) == 2)
        if (const auto* member = ScriptPlayer(aView, static_cast<uint32_t>(aOwner)))
            return member->body;
    return {};
}

bool PlaceChoice::Prefer(bool aNamed, float aDistance)
{
    if (chosen && (named != aNamed ? named : distance <= aDistance))
        return false;
    chosen = true;
    named = aNamed;
    distance = aDistance;
    return true;
}

SpatialAnswer::SpatialAnswer(SpatialTest aTest)
    : test(aTest), value(aTest == SpatialTest::Distance ? static_cast<double>(std::numeric_limits<float>::max()) : 0.)
{
}

void SpatialAnswer::Include(double aReading)
{
    if (test == SpatialTest::Distance)
    {
        if (std::isfinite(aReading) && aReading >= 0.)
            value = std::min(value, aReading);
    }
    else if (aReading != 0.)
        value = 1.;
}

bool SpatialAnswer::Complete() const
{
    return test == SpatialTest::Distance ? value == 0. : value != 0.;
}

SightTarget SightQuestion::Target(const ScriptView& aView, uint32_t aForm)
{
    if (!aForm)
        return {};
    if (const auto* player = SpatialQuestion::Player(aView, aForm))
        return {player->body};
    if (const auto it = aView.targets.find(aForm); it != aView.targets.end())
        return {it->second};
    return aForm < 0xff000000 && aForm != 0x14 ? SightTarget{{}, aForm} : SightTarget{};
}

bool SightQuestion::Current(const ScriptView& aView) const
{
    if (target.placed)
        return Target(aView, target.placed) == target;
    if (target.body == ActorLife{})
        return false;
    return std::ranges::find(aView.party, target.body, &ScriptMember::body) != aView.party.end() ||
           std::ranges::any_of(aView.targets, [&](const auto& row) { return row.second == target.body; });
}

bool SightQuestion::Asks(const ScriptMember& aMember) const
{
    return aMember.alive && !aMember.travelling && SpatialQuestion::Includes(aMember, only);
}

void SightAnswer::Include(std::optional<bool> aReading)
{
    seen |= aReading.value_or(false);
    waiting |= !aReading;
}

std::optional<bool> SightAnswer::Result() const
{
    if (!seen && waiting)
        return {};
    return seen;
}

PlaceRecord PlaceSearch::Argument(bool aFound) const
{
    // Stop unwrapping frames at the first matching argument.
    if (aFound)
        return PlaceRecord::Done;
    if (task == NativeTask::WorldSpace)
        return PlaceRecord::WorldSpace;
    return task == NativeTask::ParentCell ? PlaceRecord::Cell : PlaceRecord::Location;
}

bool PlaceSearch::Source(const ScriptView& aView, bool aFound, uint32_t aSelf)
{
    return !aFound && !ScriptPlayer(aView, aSelf);
}

std::optional<ActorKey> SightPoll::Registration(const ScriptView& aView, uint32_t aViewer)
{
    const auto* viewer = ScriptPlayer(aView, aViewer);
    return aView.host == aView.local && viewer ? viewer->copy : std::nullopt;
}

SightPoll SightPoll::Check(const ScriptView& aView, uint64_t aOwner, uint32_t aViewer, uint32_t aTarget)
{
    if (aView.local != aView.host)
        return {};
    const auto only = ScriptQuestion::Registration(aView, aOwner);
    const auto* viewer = ScriptPlayer(aView, aViewer);
    if (!viewer)
        return {aTarget == 0x14 ? SightRoute::Party : SightRoute::Original, {{}, only}};
    const SightQuestion question{SightQuestion::Target(aView, aTarget), only};
    const auto* own = ScriptPlayer(aView, 0x14);
    return {SightRoute::Camera, question, viewer->copy, own && question.Asks(*own)};
}

SightTransition SightTransition::Decide(std::optional<bool> aAnswer, uint32_t aPrevious)
{
    if (aAnswer)
        return {*aAnswer};
    // Repeat an earlier result. Mask an initial unknown for this poll, then restore the never-polled state.
    if (!aPrevious)
        return {false, true, 2};
    return {aPrevious == 1, true};
}

SightCondition SightCondition::List(bool aPassed, bool aWaiting, bool aStart)
{
    // An OR or a negated test cannot make a pending sight answer pass.
    return {aPassed && !aWaiting, aWaiting && aStart};
}

bool SightCondition::Phase(bool aPassed, bool aWaiting)
{
    // A false start advances past the phase. Keep it selected until the camera answers.
    return aPassed || aWaiting;
}

SightPost SightPost::Finish(bool aWaiting, std::optional<ScriptPost> aPost)
{
    if (!aWaiting)
        return {false, false};
    if (aPost == ScriptPost::Refused)
        return {true, false};
    return {true};
}
} // namespace Coop
