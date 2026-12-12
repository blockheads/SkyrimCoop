#pragma once
#include <core/Posted.h>
#include <quests/rules/Story.h>
#include <scripts/ScriptTypes.h>
#include <set>

namespace Coop
{
struct StoryVisit
{
    uint32_t id{};
    StorySource source{};
    uint32_t character{}, location{}; // local handle and destination form
};

struct StoryChoice
{
    bool process{};
    std::optional<ScriptCause> cause;
};

struct JournalChanges
{
    std::set<uint32_t> quests, moved;
    std::vector<JournalNotice> notices;
};

// One loaded world. Callers can hold the story manager's lock. Never resolve a handle or enter Skyrim here.
class QuestInput
{
  public:
    explicit QuestInput(bool aHost) : host(aHost) {}
    const bool host;
    Posted<std::pair<ActorLife, ObservedStory>> deeds;
    void Changed(uint32_t aQuest);
    void Moved(uint32_t aReference);
    void Notice(JournalNotice aNotice);
    [[nodiscard]] JournalChanges Drain();

    // The script owner identifies a personal system quest. An event on an alias alone proves nothing.
    void Personal(uint32_t aQuest);
    [[nodiscard]] bool Shared(uint32_t aQuest) const;
    void LocalHandle(uint32_t aHandle);
    void Raised(uint32_t aId, const ScriptMember& aPlayer);
    [[nodiscard]] StoryChoice Begin(StoryVisit aVisit, const ScriptView& aView);
    void Done(uint32_t aId);

  private:
    struct Ticket
    {
        PlayerId player{};
        ActorLife body{};
        uint32_t handle{};
        bool visited{};
    };
    mutable std::mutex m_lock;
    std::set<uint32_t> m_personal;
    JournalChanges m_changes;
    uint32_t m_localHandle{};
    PartyLocations m_locations;
    std::map<uint32_t, Ticket> m_raised;
};
} // namespace Coop
