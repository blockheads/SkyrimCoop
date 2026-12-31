#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace Coop
{
// Creates the file and never replaces one. A file it could not fill is removed again.
[[nodiscard]] bool WriteNew(const std::filesystem::path& aPath, std::string_view aBytes);
// Empty when it cannot be read.
[[nodiscard]] std::string ReadText(const std::filesystem::path& aPath);
} // namespace Coop
