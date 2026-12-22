#pragma once
namespace Hooks
{
using Frame = void (*)();
void SetFrameCallbacks(Frame aBetweenFrames, Frame aUpdate);
// Runs the lines Console::ExecuteCommand has queued. Between frames only.
void RunConsoleLines();
} // namespace Hooks
