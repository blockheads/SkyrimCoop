#include <Files.h>
#include <fstream>
#include <iterator>
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace Coop
{
bool WriteNew(const std::filesystem::path& aPath, std::string_view aBytes)
{
    // The plugin CRT aborts on ios::noreplace.
#ifdef _WIN32
    const HANDLE file =
        CreateFileW(aPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD count{};
    const bool written = WriteFile(file, aBytes.data(), static_cast<DWORD>(aBytes.size()), &count, nullptr) &&
                         count == aBytes.size();
    const bool closed = CloseHandle(file) != 0;
#else
    const int file = ::open(aPath.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (file < 0)
        return false;
    const bool written = ::write(file, aBytes.data(), aBytes.size()) == static_cast<ssize_t>(aBytes.size());
    const bool closed = ::close(file) == 0;
#endif
    if (written && closed)
        return true;
    std::error_code error;
    std::filesystem::remove(aPath, error);
    return false;
}

std::string ReadText(const std::filesystem::path& aPath)
{
    std::ifstream file(aPath, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), {}};
}
} // namespace Coop
