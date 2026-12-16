#pragma once
#include <Functions/Forms.h>

namespace Hooks
{
using ConsoleLine = void (*)(Script*, void*, uint32_t, void*, Engine::SignatureOf<441582>*);
ConsoleLine SetConsoleLine(ConsoleLine aLine);
} // namespace Hooks
