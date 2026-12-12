#pragma once
namespace Hooks
{
using Frame = void (*)();
void SetFrameCallbacks(Frame aBetweenFrames, Frame aUpdate);
} // namespace Hooks
