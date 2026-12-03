#pragma once

#include <string>
#include <string_view>

// Where a typed console line executes when a guest runs it.
enum class ConsoleRoute
{
    kLocal,
    kHost,
};

// Strips a leading `<target>.` prefix before the first whitespace and trims outer ASCII spaces.
[[nodiscard]] std::string StripConsoleTargetPrefix(std::string_view aLine);

// Decides whether a guest's console command runs locally or routes to the host.
[[nodiscard]] ConsoleRoute ClassifyConsoleCommand(std::string_view aName, bool aReferenceFunction,
                                                  bool aConditionFunction, bool aTargetIsLocalPlayer) noexcept;
