#pragma once
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <scripts/SpatialTypes.h>

namespace Coop::Native
{
// Whether an actor is a party member's character here: this game's player, or the guest's registered copy.
inline bool Plays(const ActorCopies& aCopies, const ScriptView& aView, const ScriptMember& aMember,
                  const Actor* apActor)
{
    return apActor && (aMember.player == aView.local || (aMember.copy && aCopies.Key(apActor) == aMember.copy));
}

// A party member's character, held for the call while it is still the one the party knows.
// Only touch the registration and its strong handle. The frame registry belongs to BetweenFrames.
class MemberActor
{
  public:
    MemberActor(const ActorCopies& aCopies, const ScriptView& aView, const ScriptMember* apMember)
        : m_ref(apMember && apMember->player != aView.local && apMember->copy && apMember->handle
                    ? Reference(apMember->handle, nullptr, apMember->copy->form)
                    : Reference{})
    {
        auto* actor = apMember && apMember->player == aView.local ? PlayerCharacter::Get() : m_ref.Get();
        if (apMember && Plays(aCopies, aView, *apMember, actor))
            m_pActor = actor;
    }
    [[nodiscard]] Actor* Get() const&& = delete;
    [[nodiscard]] Actor* Get() const&
    {
        return m_pActor;
    }

  private:
    Reference m_ref;
    Actor* m_pActor{};
};

template <class Read>
double Measure(const ActorCopies& aCopies, const ScriptView& aView, ActorLife aOnly, SpatialTest aTest,
               const Read& aRead)
{
    SpatialAnswer answer(aTest);
    for (const auto& member : aView.party)
    {
        if (!SpatialQuestion::Includes(member, aOnly))
            continue;
        const MemberActor actor(aCopies, aView, &member);
        if (!actor.Get())
            continue;
        answer.Include(static_cast<double>(aRead(actor.Get())));
        if (answer.Complete())
            break;
    }
    return answer.value;
}
} // namespace Coop::Native
