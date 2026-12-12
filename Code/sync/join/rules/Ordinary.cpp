#include <algorithm>
#include <array>
#include <bit>
#include <join/TransferTypes.h>
#include <join/rules/CoSaveFiles.h>
#include <join/rules/Ordinary.h>
#include <string>

namespace Coop
{
std::string_view OrdinaryStem(std::string_view aName, bool aLoading)
{
    if (aLoading)
    {
        if (!aName.ends_with(".ess"))
            return {};
        aName.remove_suffix(4);
    }
    // Conservative ASCII subset. Reject paths, alternate streams, short-name aliases and extension tricks.
    if (aName.empty() || aName.size() > 250 || aName.front() == ' ' || aName.back() == ' ')
        return {};
    std::string lower;
    for (const char c : aName)
    {
        if (c >= 'A' && c <= 'Z')
            lower.push_back(static_cast<char>(c + ('a' - 'A')));
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_')
            lower.push_back(c);
        else
            return {};
    }
    if (lower.starts_with("skyrimcoop") || lower == "con" || lower == "prn" || lower == "aux" || lower == "nul" ||
        (lower.size() == 4 && (lower.starts_with("com") || lower.starts_with("lpt")) && lower[3] >= '0' &&
         lower[3] <= '9'))
        return {};
    return aName;
}

std::optional<std::string_view> OrdinaryRecords(std::string_view aSidecar)
{
    if (const auto bytes = ReadCoSave(aSidecar))
    {
        // Replacing a single WRLD may reorder plugins but cannot shrink the section.
        const auto replaced = ProjectCoSave(aSidecar, *bytes);
        if (replaced && replaced->size() == aSidecar.size())
            return bytes;
        return {};
    }
    const auto clean = WithoutParty(aSidecar);
    if (clean && clean->size() == aSidecar.size())
        return std::string_view{};
    return {};
}

bool MatchesOrdinary(std::optional<std::string_view> aSection, const std::string* apExpected)
{
    return aSection && (apExpected ? !apExpected->empty() && *aSection == *apExpected : aSection->empty());
}

bool CompleteGame(std::string_view aGame)
{
    // WriteSaveFile can leave a short file. Check the 1.7.104 header and packed body before sharing.
    constexpr std::string_view magic = "TESV_SAVEGAME";
    constexpr auto start = magic.size() + sizeof(uint32_t);
    if (!aGame.starts_with(magic) || aGame.size() < start || aGame.size() > SaveTransfer::kMaxSave)
        return false;
    const auto word = [aGame](size_t aOffset) {
        std::array<char, sizeof(uint32_t)> bytes{};
        std::ranges::copy(aGame.substr(aOffset, bytes.size()), bytes.begin());
        return std::bit_cast<uint32_t>(bytes);
    };
    const auto header = word(magic.size());
    if (header < 14 || header > aGame.size() - start || word(start) != 12)
        return false;
    const auto end = start + header;
    const auto pixels = uint64_t{word(end - 10)} * word(end - 6);
    if (pixels > (aGame.size() - end) / 4)
        return false;
    const auto body = end + 4 * pixels;
    const auto format = word(end - 4) >> 16;
    if (!format)
        return body < aGame.size();
    return format <= 2 && aGame.size() - body > 8 && word(body) && word(body) <= SaveTransfer::kMaxSave - body &&
           word(body + 4) == aGame.size() - body - 8;
}

bool CompletePair(const PairStamp& aPair)
{
    const auto& [game, side] = aPair;
    constexpr auto limit = SaveTransfer::kMaxSave - 4;
    return game.volume == side.volume && game.index && side.index && game.index != side.index && game.modified &&
           side.modified && game.size && side.size && game.size <= limit && side.size <= limit - game.size;
}

bool ReplacedPair(const PairStamp& aBefore, const PairStamp& aAfter)
{
    // 35773 renames a new .ess.tmp over the old save. SKSE may rewrite its file in place.
    return CompletePair(aAfter) && aAfter.game.index != aBefore.game.index && aAfter.side != aBefore.side;
}

bool AwaitsWrite(const SaveReceipt& aReceipt, uintptr_t aFile)
{
    return aFile && aReceipt.file == aFile && !aReceipt.written;
}

bool ReadyToPrepare(const SaveReceipt& aReceipt, uint64_t aWorld)
{
    return aWorld && aReceipt.world == aWorld && aReceipt.serial && aReceipt.file && aReceipt.accepted &&
           aReceipt.written;
}

bool MayDistribute(uint64_t aSerial, uint64_t aWorld, uint64_t aLatest, uint64_t aHost)
{
    return aHost && aWorld == aHost && aSerial && aSerial == aLatest;
}
} // namespace Coop
