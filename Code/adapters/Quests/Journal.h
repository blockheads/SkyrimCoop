#pragma once
#include <quests/QuestPort.h>
#include <span>

struct BGSLocation;
struct TESQuestStageEvent;

namespace Coop::Native
{
class ActorCopies;

class Journal final : public QuestPort
{
  public:
    using Layout = std::optional<StoryBuffer> (*)(std::span<const StoryField>, std::span<const uint64_t>);
    using Objective = ObjectiveStep (*)(const QuestRecord&, uint16_t aIndex, uint8_t aHere, bool aSnapshot,
                                        bool aNewStart);
    Journal(ActorCopies& aCopies, Layout aLayout, Objective aObjective)
        : m_copies(aCopies), m_layout(aLayout), m_objective(aObjective)
    {
    }
    std::vector<uint32_t> Quests() override;
    std::optional<QuestRecord> Read(uint32_t aQuest) override;
    std::optional<uint16_t> Flags(uint32_t aQuest) override;
    void Open(uint32_t aQuest, JournalStart aStart) override;
    bool Word(uint32_t aQuest, const QuestText& aText) override;
    std::optional<LocatedRole> Locate(uint32_t aQuest, const RoleTarget& aRole) override;
    void Release(uint32_t aQuest, uint32_t aHandle) override;
    void Bind(uint32_t aQuest, uint32_t aSlot, uint32_t aHandle) override;
    std::vector<JournalNotice> History() override;
    void Append(const JournalNotice& aEntry) override;
    void Notice(const JournalNotice& aEntry) override;
    void Restore(const QuestRecord& aQuest, FinishNotice aNotice, bool aSnapshot, bool aNewStart) override;

    StoryReference Identify(uint32_t aHandle) override;
    uint32_t PlayerHandle() override;
    std::optional<StorySchema> Schema(uint32_t aType) override;
    std::optional<uint32_t> Raise(const StoryDeed& aDeed, const ActorKey& aPlayer) override;

    [[nodiscard]] static BGSLocation* Location(uint32_t aForm);
    [[nodiscard]] static bool Replaying();
    [[nodiscard]] static bool IsReplay(const TESQuestStageEvent& aEvent);
    static void FinishItem(const TESQuestStageEvent& aEvent);

  private:
    ActorCopies& m_copies;
    Layout m_layout;
    Objective m_objective;
};
} // namespace Coop::Native
