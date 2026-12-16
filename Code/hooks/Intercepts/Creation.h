#pragma once
#include <cstdint>

namespace Hooks
{
using OnChangeName = void (*)(uintptr_t aMenu, bool aNonempty);
void SetCreationCallback(OnChangeName aCallback);
} // namespace Hooks
