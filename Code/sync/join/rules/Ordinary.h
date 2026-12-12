#pragma once
#include <join/OrdinaryTypes.h>
#include <optional>
#include <string>
#include <string_view>

namespace Coop
{
// 35724 creates a file from a stem. 442580 reports a leaf with the extension.
[[nodiscard]] std::string_view OrdinaryStem(std::string_view aName, bool aLoading);

// An empty view means a valid sidecar without our plugin. A malformed or partial section fails.
[[nodiscard]] std::optional<std::string_view> OrdinaryRecords(std::string_view aSidecar);
[[nodiscard]] bool MatchesOrdinary(std::optional<std::string_view> aSection, const std::string* apExpected);
[[nodiscard]] bool CompleteGame(std::string_view aGame);

[[nodiscard]] bool CompletePair(const PairStamp& aPair);
[[nodiscard]] bool ReplacedPair(const PairStamp& aBefore, const PairStamp& aAfter);

// 109353 can finish before or after Save_Impl returns. Only their intersection is a receipt.
struct SaveReceipt
{
    uint64_t serial{};
    uint64_t world{};
    uintptr_t file{};
    bool accepted{};
    bool written{};
};

[[nodiscard]] bool AwaitsWrite(const SaveReceipt& aReceipt, uintptr_t aFile);
[[nodiscard]] bool ReadyToPrepare(const SaveReceipt& aReceipt, uint64_t aWorld);
[[nodiscard]] bool MayDistribute(uint64_t aSerial, uint64_t aWorld, uint64_t aLatest, uint64_t aHost);
} // namespace Coop
