#pragma once

#include "CommandUse.h"

#include <nlohmann/json.hpp>

#include <string>

namespace TestHarness
{
// Refuse a malformed request or non-UTF-8 response without losing the next command.
inline std::string DumpReply(const auto& acBuild, const nlohmann::json& acUse = nullptr)
{
    const auto encode = [&](nlohmann::json aReply) {
        if (!acUse.is_null())
            aReply["harness"] = acUse;
        return aReply.dump();
    };
    try
    {
        return encode(acBuild());
    }
    catch (const nlohmann::json::exception& acError)
    {
        return encode({{"ok", false}, {"error", std::string("bad reply: ") + acError.what()}});
    }
}

inline std::string DumpCommandReply(const std::string& acLine, const auto& acCommand)
{
    const auto request = nlohmann::json::parse(acLine, nullptr, false);
    return DumpReply([&] { return acCommand(request); }, CommandUse(request));
}
} // namespace TestHarness
