#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace TestHarness::ConsoleOutput
{
void Connect();

// Runs the line now, between frames, and returns what it printed. A target runs it on that reference, as the
// console's selected one (the console takes no ID.command for an id starting with a digit).
std::vector<std::string> Run(const std::string& acLine, uint32_t aTargetFormId);
} // namespace TestHarness::ConsoleOutput
