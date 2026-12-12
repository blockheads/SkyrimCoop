#include <Forms/BGSKeyword.h>
#include <Forms/BGSLocation.h>
#include <Functions/Misc.h>
#include <Misc/BGSStoryEvent.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <VersionDb.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Quests/Journal.h>
#include <adapters/Quests/Story.h>
#include <utility>

namespace Coop::Native
{
namespace
{
thread_local const ScriptCause* s_judged{};

StorySource Source(uint32_t aIndex)
{
    POINTER_SKYRIMSE(uint32_t, start, 380097);
    POINTER_SKYRIMSE(uint32_t, kill, 380067);
    POINTER_SKYRIMSE(uint32_t, location, 380069);
    if (aIndex == *start.Get())
        return StorySource::QuestStart;
    if (aIndex == *kill.Get())
        return StorySource::Kill;
    return aIndex == *location.Get() ? StorySource::Arrival : StorySource::Ordinary;
}

std::optional<uint32_t> Index(uint32_t aType)
{
    const auto* manager = BGSStoryEventManager::Get();
    for (uint32_t i = 0; manager && i < manager->registeredEvents.length; ++i)
        if (manager->registeredEvents.data[i].uniqueID == aType)
            return i;
    return {};
}

std::optional<StorySchema> Registered(uint32_t aIndex)
{
    const auto* manager = BGSStoryEventManager::Get();
    if (!manager || aIndex >= manager->registeredEvents.length)
        return {};
    const auto& type = manager->registeredEvents.data[aIndex];
    StorySchema result{type.uniqueID, Source(aIndex)};
    if (const auto* members = type.members)
    {
        if (members->length > 6 || (members->length && !members->data))
            return {};
        for (uint32_t i = 0; i < members->length; ++i)
        {
            const auto field = members->data[i].type;
            if (field > static_cast<uint32_t>(StoryField::Keyword))
                return {};
            result.fields.push_back(static_cast<StoryField>(field));
        }
    }
    return result;
}

uint32_t Form(uint64_t aValue)
{
    const auto* form = reinterpret_cast<const TESForm*>(aValue);
    return form ? form->formID : 0;
}

std::optional<uint64_t> NativeValue(StoryField aField, StoryMember aMember, const Actor& aPlayer)
{
    switch (aMember.kind)
    {
    case StoryKind::Empty: return 0;
    case StoryKind::Number: return aMember.value;
    case StoryKind::Player: return aPlayer.GetHandle().handle.iBits;
    case StoryKind::Reference:
    {
        const auto* ref = Cast<TESObjectREFR>(TESForm::GetById(aMember.value));
        if (!ref || ref->IsDeleted() || ref->formType == Actor::Type)
            return {};
        return ref->GetHandle().handle.iBits;
    }
    case StoryKind::Form:
    {
        auto* form = TESForm::GetById(aMember.value);
        if (!form || form->IsDeleted() || form->formType == Actor::Type ||
            (aField == StoryField::Location && !Cast<BGSLocation>(form)) ||
            (aField == StoryField::Keyword && !Cast<BGSKeyword>(form)))
            return {};
        return reinterpret_cast<uint64_t>(form);
    }
    }
    return {};
}
} // namespace

const ScriptCause* ActiveStory() noexcept
{
    return s_judged;
}

StoryScope::StoryScope(const ScriptCause* apCause) : m_previous(std::exchange(s_judged, apCause))
{
}

StoryScope::~StoryScope()
{
    s_judged = m_previous;
}

std::optional<ObservedStory> ObserveStory(const BGSStoryEvent& aEvent)
{
    // 32330 is under the queue lock. Copy form numbers while pointers are valid and defer all handle lookups.
    auto schema = Registered(aEvent.index);
    if (!schema || schema->source == StorySource::QuestStart || schema->source == StorySource::Kill)
        return {};
    ObservedStory result{std::move(*schema)};
    for (size_t i = 0; i < result.schema.fields.size(); ++i)
    {
        const auto field = result.schema.fields[i];
        result.values[i] = field == StoryField::Handle || field == StoryField::Integer
                               ? static_cast<uint32_t>(aEvent.members[i])
                               : Form(aEvent.members[i]);
    }
    return result;
}

StoryVisit VisitStory(const BGSStoryEvent& aEvent)
{
    StoryVisit result{aEvent.id, Source(aEvent.index)};
    if (result.source == StorySource::Arrival)
    {
        result.character = static_cast<uint32_t>(aEvent.members[0]);
        result.location = Form(aEvent.members[2]);
    }
    else if (result.source == StorySource::Kill)
        result.character = static_cast<uint32_t>(aEvent.members[1]);
    return result;
}

StoryReference Journal::Identify(uint32_t aHandle)
{
    if (const auto* ref = TESObjectREFR::GetByHandle(aHandle); ref && !ref->IsDeleted())
        return {ref->formID, ref->formType == Actor::Type};
    return {};
}

uint32_t Journal::PlayerHandle()
{
    const auto* player = PlayerCharacter::Get();
    return player ? player->GetHandle().handle.iBits : 0;
}

std::optional<StorySchema> Journal::Schema(uint32_t aType)
{
    const auto index = Index(aType);
    return index ? Registered(*index) : std::nullopt;
}

std::optional<uint32_t> Journal::Raise(const StoryDeed& aDeed, const ActorKey& aPlayer)
{
    auto* manager = BGSStoryEventManager::Get();
    const auto index = Index(aDeed.type);
    const auto schema = index ? Registered(*index) : std::nullopt;
    const auto player = m_copies.ResolvePlayer(aPlayer);
    if (!manager || !index || !schema || !player.Get() || schema->fields.size() != aDeed.members.size())
        return {};
    std::vector<uint64_t> values;
    for (size_t i = 0; i < aDeed.members.size(); ++i)
    {
        const auto value = NativeValue(schema->fields[i], aDeed.members[i], *player.Get());
        if (!value)
            return {};
        values.push_back(*value);
    }
    const auto raw = m_layout(schema->fields, values);
    if (!raw)
        return {};
    ENGINE_FUNCTION(add, 32359);
    return add(manager, *index, raw->data());
}
} // namespace Coop::Native
