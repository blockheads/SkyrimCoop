#pragma once

#include <nlohmann/json.hpp>

#include <string>

namespace TestHarness
{
// Refuse a malformed request or non-UTF-8 response without losing the next command.
inline std::string DumpReply(const auto& acBuild)
{
    try
    {
        return acBuild().dump();
    }
    catch (const nlohmann::json::exception& acError)
    {
        return nlohmann::json{{"ok", false}, {"error", std::string("bad reply: ") + acError.what()}}.dump();
    }
}
} // namespace TestHarness
