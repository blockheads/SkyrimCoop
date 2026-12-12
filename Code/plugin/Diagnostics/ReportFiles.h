#pragma once
#include <Diagnostics/LogRing.h>
#include <Diagnostics/MessageTrail.h>
#include <filesystem>
#include <tools/PartyTypes.h>

namespace Diagnostics
{
// All input is owned by the writer. No game, graph or native reference survives the frame.
struct ReportFiles
{
    Coop::ReportJob job;
    std::filesystem::path root, saves;
    std::string build, snapshot;
    int64_t timestamp{};
    std::vector<LogLine> log;
    std::vector<MessageEntry> messages;
};

[[nodiscard]] std::filesystem::path WritePart(const ReportFiles& aReport);
} // namespace Diagnostics
