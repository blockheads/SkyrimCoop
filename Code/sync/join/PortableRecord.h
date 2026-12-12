#pragma once
#include <Values/WorldSave.h>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace Coop
{
// Independent of world saves. Version 7 is the first guest file format on this branch.
inline constexpr uint32_t kPortableVersion = 11;
inline constexpr size_t kMaxPortableBytes = size_t{8} * 1024 * 1024;

[[nodiscard]] std::optional<std::string> EncodePortable(const Character& aCharacter);
[[nodiscard]] std::optional<Character> DecodePortable(std::string_view aRecord);
} // namespace Coop
