#pragma once
#include <ScopedSet.h>
#include <adapters/Dialogue/Conversations.h>

namespace Coop::Native
{
// The candidate for 25544 and its condition calls. An INFO is known only after the judgement.
class LineJudgement
{
  public:
    LineJudgement(const TESTopic& aTopic, Actor& aSpeaker, Actor& aCharacter, const LineCause& aCandidate);

  private:
    DialogueContext m_context;
    ScopedSet<const DialogueContext*> m_scope;
};
} // namespace Coop::Native
