#include <join/LocalCharacters.h>

#include <Wire/Archive.h>
#include <join/SaveTransfer.h>
#include <join/rules/Arrival.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <string>
#include <string_view>
#include <system_error>

namespace Coop
{
namespace
{
namespace fs = std::filesystem;
constexpr size_t kMaxRecord = size_t{8} * 1024 * 1024;
constexpr size_t kDigestSize = 32;
constexpr size_t kMaxCharacters = 256;
constexpr size_t kMaxLoadedBytes = size_t{64} * 1024 * 1024;

fs::path Filename(const Character& aCharacter)
{
    return std::format("{:016x}-{:016x}.rec", aCharacter.account, static_cast<uint64_t>(aCharacter.id));
}

bool Decode(std::string_view aPayload, Character& aCharacter)
{
    Wire::Buffer::Reader reader(aPayload);
    uint64_t version{};
    Wire::Read(reader, version);
    if (reader.Failed() || version != LocalCharacters::kVersion)
        return false;
    Wire::Read(reader, aCharacter);
    return !reader.Failed() && reader.BitsLeft() < 8 && ValidCharacter(aCharacter);
}

bool Read(const fs::path& aPath, uint64_t aAccount, size_t& aRemaining, Character& aCharacter)
{
    std::ifstream file(aPath, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(file.tellg());
    if (size <= static_cast<std::streamoff>(kDigestSize) || size > static_cast<std::streamoff>(kMaxRecord) ||
        static_cast<size_t>(size) > aRemaining)
        return false;
    std::string bytes(static_cast<size_t>(size), '\0');
    file.seekg(0);
    if (!file.read(bytes.data(), size))
        return false;
    const std::string_view record(bytes);
    const auto payload = record.substr(0, record.size() - kDigestSize);
    if (record.substr(payload.size()) != SaveTransfer::Digest(payload) || !Decode(payload, aCharacter) ||
        aCharacter.account != aAccount || Filename(aCharacter) != aPath.filename())
        return false;
    aRemaining -= record.size();
    return true;
}
} // namespace

std::vector<Character> LocalCharacters::Load(uint64_t aAccount, Skipped aSkipped) const
{
    std::vector<Character> characters;
    if (!aAccount || m_directory.empty())
        return characters;
    const fs::path prefix = std::format("{:016x}-", aAccount);
    size_t remaining = kMaxLoadedBytes;
    std::error_code error;
    for (fs::directory_iterator it(m_directory, error), end; !error && it != end; it.increment(error))
    {
        const auto name = it->path().filename();
        if (!name.native().starts_with(prefix.native()) || name.extension() != ".rec" ||
            !fs::is_regular_file(it->symlink_status(error)))
            continue;
        Character character;
        if (Read(it->path(), aAccount, remaining, character))
            characters.push_back(std::move(character));
        else if (aSkipped)
            aSkipped(it->path());
        if (characters.size() == kMaxCharacters || remaining <= kDigestSize)
            break;
    }
    std::ranges::sort(characters, {}, &Character::id);
    return characters;
}

bool LocalCharacters::Store(const Character& aCharacter) const
{
    if (m_directory.empty() || !aCharacter.account || !ValidCharacter(aCharacter))
        return false;

    // Wire bounds lists on read and can shorten strings on write. Never replace a snapshot
    // unless the bounded encoding reproduces every field.
    Wire::Buffer buffer(kMaxRecord - kDigestSize);
    Wire::Buffer::Writer writer(buffer.First(buffer.GetSize()));
    Wire::Write(writer, LocalCharacters::kVersion);
    Wire::Write(writer, aCharacter);
    auto bytes = buffer.ToString(writer.Size());
    Character decoded;
    if (!Decode(bytes, decoded) || decoded != aCharacter)
        return false;
    bytes += SaveTransfer::Digest(bytes);

    std::error_code error;
    fs::create_directories(m_directory, error);
    if (error)
        return false;
    const auto target = m_directory / Filename(aCharacter);
    auto temporary = target;
    temporary += std::format(".{}.tmp", std::chrono::steady_clock::now().time_since_epoch().count());
    std::ofstream file(temporary, std::ios::binary | std::ios::noreplace);
    if (!file)
        return false;
    file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    file.close();
    if (file)
    {
        fs::rename(temporary, target, error);
        if (!error)
            return true;
    }
    fs::remove(temporary, error);
    return false;
}
} // namespace Coop
