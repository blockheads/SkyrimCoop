#pragma once

#include <cstddef>

// An object's class from its MSVC RTTI (the CompleteObjectLocator before its vtable). Never faults: every address is
// checked before it is read (our crash handler takes any access violation for a crash).
namespace Rtti
{
// Read the class name and check for a TESForm base with one address check.
bool ClassName(const void* apObject, char* apOut, size_t aSize, bool& aIsForm) noexcept;
} // namespace Rtti
