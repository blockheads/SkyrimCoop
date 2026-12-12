#pragma once
#include <ScopedSet.h>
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

  private:
    ScopedSet<const ScriptCause*> m_scope;
};
} // namespace Coop::Native
