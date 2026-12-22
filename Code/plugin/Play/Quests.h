#pragma once
#include <cstdint>

struct TESForm;
namespace Coop
{
struct QuestPort;
namespace Native
{
class ActorCopies;
}
namespace Runtime
{
void ConnectQuests(const Native::ActorCopies& aActors);
void QuestChange(const TESForm* apForm, uint32_t aFlags);
void QuestMoved(uint32_t aForm);
[[nodiscard]] QuestPort& QuestJournal(Native::ActorCopies& aActors);
} // namespace Runtime
} // namespace Coop
