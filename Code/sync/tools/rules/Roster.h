#pragma once
#include <Values/ActorPresentation.h>
#include <Values/CharacterSheet.h>
#include <tools/PartyTypes.h>
#include <vector>

namespace Coop
{
[[nodiscard]] float PartyHealth(const ActorCondition& aState) noexcept;
[[nodiscard]] PartyProfile DescribeMember(PlayerId aPlayer, ActorLife aBody, bool aAlive, const CharacterSheet* apSheet,
                                          const ActorRecord* apActor);
[[nodiscard]] PartyProfile SnapshotMember(PartyProfile aMember, bool aAlive, const ActorRecord* apActor);
[[nodiscard]] PartyProfile WithLife(PartyProfile aMember, ActorLife aBody, bool aAlive);
[[nodiscard]] PartyProfile WithSheet(PartyProfile aMember, PlayerId aPlayer, const CharacterSheet& aSheet);
[[nodiscard]] PlayerId PlayerOf(const PartyProfiles& aMembers, ActorLife aBody);
[[nodiscard]] bool CanShowMember(const PartyProfile* apPrevious, const MemberChange& aChange);
[[nodiscard]] std::optional<PartyProfile> ObserveMember(const PartyProfile* apMember, const ActorRecord& aActor);
[[nodiscard]] std::optional<ChatLine> MemberNotice(const PartyProfile* apPrevious, const MemberChange& aChange,
                                                   PlayerId aLocal, const PartyProfile* apKiller = nullptr);
[[nodiscard]] std::vector<PartyRow> DescribeRoster(const PartyProfiles& aMembers, PlayerId aLocal, PlayerId aHost);
} // namespace Coop
