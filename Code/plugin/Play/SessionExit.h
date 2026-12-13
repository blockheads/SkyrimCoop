#pragma once
#include <NoCopyMove.h>
#include <memory>

namespace Coop::Runtime
{
// Declare immediately after the global session owner so this guard dies first. Disconnect and
// hot unload reset the owner on the game thread. At process exit the CRT can already have
// destroyed the native ports. Leave a surviving game to the OS without calling into Skyrim.
template <class T> class SessionExit
{
  public:
    explicit SessionExit(std::unique_ptr<T>& aOwner) noexcept : m_owner(aOwner)
    {
    }
    NO_COPY_MOVE(SessionExit);
    ~SessionExit()
    {
        (void)m_owner.release(); // NOLINT(bugprone-unused-return-value): OS reclamation at process exit
    }

  private:
    std::unique_ptr<T>& m_owner;
};
} // namespace Coop::Runtime
