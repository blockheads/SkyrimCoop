#pragma once
#include <quests/QuestTypes.h>
#include <scripts/ScriptTypes.h>

struct BGSStoryEvent;

namespace Coop::Native
{
[[nodiscard]] std::optional<ObservedStory> ObserveStory(const BGSStoryEvent& aEvent);
[[nodiscard]] StoryVisit VisitStory(const BGSStoryEvent& aEvent);
// Only while the native story tree visits this event. Never retain the returned pointer.
[[nodiscard]] const ScriptCause* ActiveStory() noexcept;
class StoryScope
{
  public:
    explicit StoryScope(const ScriptCause* apCause);
    ~StoryScope();
    StoryScope(const StoryScope&) = delete;
    StoryScope& operator=(const StoryScope&) = delete;

  private:
    const ScriptCause* m_previous;
};
} // namespace Coop::Native
