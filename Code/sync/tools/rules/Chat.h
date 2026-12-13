#pragma once
#include <optional>
#include <party/OwnershipTypes.h>
#include <party/PaymentTypes.h>
#include <span>
#include <string_view>
#include <tools/PartyTypes.h>

namespace Coop
{
[[nodiscard]] std::string ChatText(std::string_view aText);
[[nodiscard]] std::string PartyName(std::string_view aName, PlayerId aPlayer, std::string_view aPrevious = {});
[[nodiscard]] ChatCommand ParseCommand(std::string_view aText);
[[nodiscard]] ChatCommand DecideCommand(std::string_view aText, bool aPlaying, bool aHost,
                                        std::optional<uint32_t> aDifficulty, bool aChatOnly = false);
[[nodiscard]] std::optional<PartySpeech> DecideSpeech(PlayerId aSender, bool aMember, std::string_view aText);
[[nodiscard]] bool ValidReport(std::string_view aText);
[[nodiscard]] ChatLine SystemLine(std::string_view aText);
[[nodiscard]] bool AnnounceGift(GrantCause aCause, ItemId aItem, std::span<const Holding> aCredits);
[[nodiscard]] std::string DescribePartyItem(const StackKey& aItem, std::string_view aFormName,
                                            const PartyProfile* apFinder);
[[nodiscard]] std::optional<ChatLine> DescribeSpeech(const PartySpeech& aSpeech, const PartyProfile* apSpeaker);
[[nodiscard]] ChatLine DescribeDeath(const PartyProfile& aVictim, const PartyProfile* apKiller);
} // namespace Coop
