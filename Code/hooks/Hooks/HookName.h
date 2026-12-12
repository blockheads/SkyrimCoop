#pragma once
#include <string>
#include <string_view>

namespace Hooks::SidesDetail
{
// clang-cl and GCC print a substitution list. MSVC prints the specialization inline.
constexpr std::string_view DetourName(std::string_view aSignature)
{
    if (const auto start = aSignature.find("T = "); start != std::string_view::npos)
    {
        aSignature.remove_prefix(start + 4);
        aSignature = aSignature.substr(0, aSignature.find_first_of(";]"));
    }
    else
    {
        constexpr std::string_view prefix = "NameOf<";
        const auto startName = aSignature.find(prefix);
        const auto end = aSignature.rfind(">(");
        if (startName == std::string_view::npos || end == std::string_view::npos || end <= startName + prefix.size())
            return {};
        aSignature = aSignature.substr(0, end);
        aSignature.remove_prefix(startName + prefix.size());
        if (aSignature.ends_with(' '))
            aSignature.remove_suffix(1);
    }
    const auto type = aSignature.substr(0, aSignature.find('<'));
    return aSignature.substr(type.find_last_of(": ") + 1);
}

template <class T> const char* NameOf() noexcept
{
    if constexpr (!T::kRecorded)
        return nullptr;
    // Inside a lambda these macros describe operator() instead of the enclosing function.
#ifdef _MSC_VER
    constexpr auto name = DetourName(__FUNCSIG__);
#else
    constexpr auto name = DetourName(__PRETTY_FUNCTION__);
#endif
    static_assert(!name.empty());
    static const std::string channel(name);
    return channel.c_str();
}
} // namespace Hooks::SidesDetail
