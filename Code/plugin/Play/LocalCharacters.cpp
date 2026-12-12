#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <join/PortableRecord.h>
#include <plugin/Play/LocalCharacters.h>
#include <system_error>

namespace Coop
{
namespace
{
namespace fs = std::filesystem;
constexpr size_t kMaxCharacters = 256;
constexpr size_t kMaxLoadedBytes = size_t{64} * 1024 * 1024;

fs::path Filename(const Character& aCharacter)
{
    return std::format("{:016x}-{:016x}.rec", aCharacter.account, static_cast<uint64_t>(aCharacter.id));
}

bool Read(const fs::path& aPath, uint64_t aAccount, size_t& aRemaining, Character& aCharacter)
{
    std::ifstream file(aPath, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::streamoff>(file.tellg());
    if (size <= 0 || size > static_cast<std::streamoff>(kMaxPortableBytes) || static_cast<size_t>(size) > aRemaining)
        return false;
    std::string bytes(static_cast<size_t>(size), '\0');
    file.seekg(0);
    if (!file.read(bytes.data(), size))
        return false;
    auto loaded = DecodePortable(bytes);
    if (!loaded || loaded->account != aAccount || Filename(*loaded) != aPath.filename())
        return false;
    aCharacter = std::move(*loaded);
    aRemaining -= bytes.size();
    return true;
}

// The Windows CRT used by the plugin aborts on ios::noreplace. Claim a fresh directory
// instead. A second writer that draws the same name must never open or remove the first one's file.
bool Replace(const fs::path& aTarget, const std::string& aBytes)
{
    std::error_code error;
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto staging = aTarget.parent_path() / std::format(".{:016x}.tmp", tick);
    if (!fs::create_directory(staging, error))
        return false;
    const auto temporary = staging / "record";
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    if (file)
    {
        file.write(aBytes.data(), static_cast<std::streamsize>(aBytes.size()));
        file.close();
    }
    if (file)
        fs::rename(temporary, aTarget, error);
    const bool replaced = file && !error;
    if (!replaced)
        fs::remove(temporary, error);
    fs::remove(staging, error);
    return replaced;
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
        if (characters.size() == kMaxCharacters || !remaining)
            break;
    }
    std::ranges::sort(characters, {}, &Character::id);
    return characters;
}

bool LocalCharacters::Store(const Character& aCharacter) const
{
    if (m_directory.empty())
        return false;

    const auto bytes = EncodePortable(aCharacter);
    if (!bytes)
        return false;
    std::error_code error;
    fs::create_directories(m_directory, error);
    return !error && Replace(m_directory / Filename(aCharacter), *bytes);
}
} // namespace Coop
