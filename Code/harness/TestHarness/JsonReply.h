#pragma once

#include "CommandUse.h"

#include <nlohmann/json.hpp>

#include <string>

namespace TestHarness
{
// The reply to one request line. A malformed request or a non-UTF-8 reply is refused, and the next command still runs.
inline std::string DumpCommandReply(const std::string& acLine, const auto& acCommand)
{
    const auto request = nlohmann::json::parse(acLine, nullptr, false);
    const auto encode = [&](nlohmann::json aReply) {
        aReply["harness"] = CommandUse(request);
        return aReply.dump();
    };
    try
    {
        return encode(acCommand(request));
    }
    catch (const nlohmann::json::exception& acError)
    {
        return encode({{"ok", false}, {"error", std::string("bad reply: ") + acError.what()}});
    }
}
} // namespace TestHarness
