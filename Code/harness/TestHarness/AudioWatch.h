#pragma once

#include "TestHarness/Commands.h"

#include <span>

namespace TestHarness::AudioWatch
{
std::span<const TestHarness::Command> Commands();
void Poll();
void Shutdown();
} // namespace TestHarness::AudioWatch
