#include <join/CharacterChoice.h>

#include <join/SaveNames.h>
#include <Structs/PlayerRecord.h>

#include <algorithm>
#include <cstring>
#include <format>
#include <map>

namespace CharacterChoice
{
namespace
{
struct Reader
{
    std::string_view Data;
    bool Ok = true;

    template <class T> T Read() noexcept
    {
        T value{};
        if (Data.size() < sizeof(T))
        {
            Ok = false;
            return value;
        }
        std::memcpy(&value, Data.data(), sizeof(T));
        Data.remove_prefix(sizeof(T));
        return value;
    }
    // A save string (36001): a u16 length, then its bytes.
    std::string String() noexcept
    {
        const auto cSize = Read<uint16_t>();
        if (!Ok || Data.size() < cSize)
        {
            Ok = false;
            return {};
        }
        std::string text(Data.substr(0, cSize));
        Data.remove_prefix(cSize);
        return text;
    }
};
} // namespace

std::optional<SaveHeader> ParseHeader(std::string_view aBytes) noexcept
{
    // "TESV_SAVEGAME", the header block's size, then its fields in WriteSaveHeader's order.
    constexpr std::string_view cMagic = "TESV_SAVEGAME";
    if (!aBytes.starts_with(cMagic))
        return std::nullopt;
    Reader reader{aBytes.substr(cMagic.size())};
    const auto cSize = reader.Read<uint32_t>();
    if (!reader.Ok || reader.Data.size() < cSize)
        return std::nullopt;
    reader.Data = reader.Data.substr(0, cSize);
    // 35674 reads nothing more from versions below 7.
    if (reader.Read<uint32_t>() < 7 || !reader.Ok)
        return std::nullopt;
    SaveHeader header;
    (void)reader.Read<uint32_t>(); // save number
    header.Name = reader.String();
    header.Level = reader.Read<uint32_t>();
    header.Place = reader.String();
    (void)reader.String(); // game date
    (void)reader.String(); // race editor id
    (void)reader.Read<uint16_t>(); // sex
    (void)reader.Read<float>();    // experience
    (void)reader.Read<float>();    // experience to the next level
    const uint64_t cLow = reader.Read<uint32_t>();
    const uint64_t cHigh = reader.Read<uint32_t>();
    header.FileTime = cHigh << 32 | cLow;
    if (!reader.Ok)
        return std::nullopt;
    return header;
}

bool IsOf(std::string_view aAccount, std::string_view aKey) noexcept
{
    return !aAccount.empty() && aKey.starts_with(aAccount) && (aKey.size() == aAccount.size() || aKey[aAccount.size()] == '/');
}

std::string NextKey(const std::string& acAccount, const std::vector<CharacterSummary>& acKept) noexcept
{
    const auto cTaken = [&](const std::string& acKey) {
        return std::ranges::any_of(acKept, [&](const CharacterSummary& acKept) { return acKept.Key == acKey; });
    };
    if (!cTaken(acAccount))
        return acAccount;
    for (int i = 2;; ++i)
        if (auto key = std::format("{}/{}", acAccount, i); !cTaken(key))
            return key;
}

std::vector<CharacterOption> Options(const std::vector<CharacterSummary>& acKept, const PlayerRecord* apBrought,
                                     const std::vector<OwnSave>& acOwnSaves, bool aAtMainMenu) noexcept
{
    using enum CharacterOption::Kind;
    std::vector<CharacterOption> options;
    // A player keeps at most kMaxCharacters in the host's save: past that, only those (the host lists no more).
    const bool cRoom = acKept.size() < CharacterSummary::kMaxCharacters;
    if (apBrought && cRoom)
        options.push_back({.Type = kBring, .Name = apBrought->Name, .Level = apBrought->Level});
    for (const auto& cKept : acKept)
        options.push_back({.Type = kKept, .Key = cKept.Key, .Name = cKept.Name, .Level = cKept.Level});
    if (!aAtMainMenu || !cRoom)
        return options;

    // Each character's newest save: the engine's catalogue keys a character by its name's {id, modded} (35799, 35924).
    std::map<std::pair<uint32_t, bool>, std::pair<const OwnSave*, SaveHeader>> newest;
    for (const auto& cSave : acOwnSaves)
    {
        const auto cCharacter = SaveNames::CharacterOf(cSave.Name);
        auto header = ParseHeader(cSave.Bytes);
        if (!cCharacter.Id || !header)
            continue;
        auto [it, cNew] = newest.try_emplace(std::pair{cCharacter.Id, cCharacter.Modded}, &cSave, *header);
        if (!cNew && header->FileTime > it->second.second.FileTime)
            it->second = {&cSave, std::move(*header)};
    }
    std::vector<std::pair<const OwnSave*, SaveHeader>> saves;
    for (auto& [cId, save] : newest)
        saves.push_back(std::move(save));
    std::ranges::sort(saves, [](const auto& acA, const auto& acB) { return acA.second.FileTime > acB.second.FileTime; });
    for (auto& [cpSave, header] : saves)
        options.push_back({.Type = kOwnSave, .Key = cpSave->Name, .Name = std::move(header.Name),
                           .Level = static_cast<uint16_t>(std::min<uint32_t>(header.Level, 0xFFFF)), .Place = std::move(header.Place)});
    options.push_back({.Type = kNew});
    return options;
}
} // namespace CharacterChoice
