#pragma once

namespace Base
{
// Names a thread for debuggers, Tracy and the harness sampler (SetThreadDescription).
bool SetThreadName(void* apThreadHandle, const char* apThreadName);
} // namespace Base
