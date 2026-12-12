#pragma once
#include <atomic>
#include <core/Posted.h>
#include <memory>
#include <quests/rules/Story.h>
#include <scripts/ScriptTypes.h>
#include <set>

namespace Coop
{
struct JournalChanges
{
    std::set<uint32_t> quests, moved;
    std::vector<JournalNotice> notices;
};

class ScriptCallbacks;

// One loaded world. Callers can hold the story manager's lock. Never resolve a handle or enter Skyrim here.
class QuestInput
{
  public:
    explicit QuestInput(bool aHost) : host(aHost) {}
    const bool host;
    std::shared_ptr<const ScriptCallbacks> scripts; // Bound once, before publication.
    Posted<std::pair<ActorLife, ObservedStory>> deeds;
    void Changed(uint32_t aQuest);
    void Watch(std::set<uint32_t> aForms);
    void Moved(uint32_t aReference);
    void Notice(JournalNotice aNotice);
    [[nodiscard]] JournalChanges Drain();

    // A missing slot reads the original save. An explicit empty slot hides even a saved target.
    [[nodiscard]] std::optional<RoleAddress> Role(uint32_t aQuest, uint32_t aSlot) const;
    [[nodiscard]] ShownRoles Roles(uint32_t aQuest) const;
    void Show(uint32_t aQuest, ShownRoles aRoles, bool aStopped);

    // The script owner identifies a personal system quest. An event on an alias alone proves nothing.
    void Personal(uint32_t aQuest);
    [[nodiscard]] bool Shared(uint32_t aQuest) const;
    void LocalHandle(uint32_t aHandle);
    void Raised(uint32_t aId, const ScriptMember& aPlayer);
    [[nodiscard]] StoryChoice Begin(StoryVisit aVisit, const ScriptView& aView);
    void Done(uint32_t aId);

  private:
    std::atomic<std::shared_ptr<const std::set<uint32_t>>> m_watched;
    // Leaf lock. Only copy facts under it, never call the engine, a port or another inbox.
    mutable std::mutex m_lock;
    std::map<uint32_t, ShownRoles> m_shown;
    std::set<uint32_t> m_personal, m_stopped;
    JournalChanges m_changes;
    uint32_t m_localHandle{};
    PartyLocations m_locations;
    std::map<uint32_t, StoryTicket> m_raised;
};
} // namespace Coop
