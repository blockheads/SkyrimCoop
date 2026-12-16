#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <join/PortableRecord.h>
#include <plugin/Play/LocalCharacters.h>
#include <string_view>
#include <system_error>
#if defined(_WIN32)
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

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

// The plugin CRT aborts on ios::noreplace. Only the writer that creates the file may clean it up.
bool Replace(const fs::path& aTarget, std::string_view aBytes)
{
    const auto tick = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto temporary = aTarget.parent_path() / std::format(".{:016x}.tmp", tick);
#if defined(_WIN32)
    const HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL,
                                    nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD count{};
    const bool written = WriteFile(file, aBytes.data(), static_cast<DWORD>(aBytes.size()), &count, nullptr) &&
                         count == aBytes.size();
    const bool closed = CloseHandle(file) != 0;
#else
    const int file = ::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (file < 0)
        return false;
    const bool written = ::write(file, aBytes.data(), aBytes.size()) == static_cast<ssize_t>(aBytes.size());
    const bool closed = ::close(file) == 0;
#endif

    // Rename publishes a complete file without forcing a disk flush. The digest rejects damage after power loss.
    std::error_code error;
    if (written && closed)
    {
        fs::rename(temporary, aTarget, error);
        if (!error)
            return true;
    }
    fs::remove(temporary, error);
    return false;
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

bool LocalCharacters::Matches(const Character& aCharacter) const
{
    const auto path = m_directory / Filename(aCharacter);
    size_t remaining = kMaxPortableBytes;
    Character saved;
    std::error_code error;
    return !m_directory.empty() && fs::is_regular_file(fs::symlink_status(path, error)) &&
           Read(path, aCharacter.account, remaining, saved) && saved == aCharacter;
}

bool LocalCharacters::Store(const Character& aCharacter, size_t* apEncodedBytes) const
{
    if (apEncodedBytes)
        *apEncodedBytes = 0;
    if (m_directory.empty())
        return false;

    const auto bytes = EncodePortable(aCharacter);
    if (!bytes)
        return false;
    if (apEncodedBytes)
        *apEncodedBytes = bytes->size();
    std::error_code error;
    fs::create_directories(m_directory, error);
    return !error && Replace(m_directory / Filename(aCharacter), *bytes);
}
} // namespace Coop
