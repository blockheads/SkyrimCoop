#pragma once

#include <NoCopyMove.h>
#include <physics/BodyRead.h>
#include <physics/IBodyReads.h>

struct bhkWorldObject;

// A rigid body's read, under its world's read lock.
[[nodiscard]] bool ReadBody(const bhkWorldObject& acBody, BodyRead& aRead) noexcept;

// This game's physics as PhysicsBodies reads it: the change funnel's havok moves (watched while it lives) and the
// engine's bodies and nodes. One at a time: the funnel's moved set is shared.
class BodyReads final : public IBodyReads
{
public:
    BodyReads() noexcept;
    ~BodyReads() noexcept override;

    NO_COPY_MOVE(BodyReads);

    [[nodiscard]] std::vector<uint32_t> TakeMovedReferences() noexcept override;
    [[nodiscard]] uint32_t PlayerInRagdoll() noexcept override;
    [[nodiscard]] uint32_t PlayerHolds() noexcept override;
    [[nodiscard]] std::optional<Reference> ReadReference(uint32_t aFormId, bool aBodies = true) noexcept override;
    void WriteNode(uint32_t aFormId, uint8_t aIndex) noexcept override;
};
