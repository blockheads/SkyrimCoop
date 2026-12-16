#include <game/Game.h>
#include <inventory/rules/Pickup.h>
#include <party/rules/Actors.h>

namespace Coop
{
BodyWorld Game::Host::PhysicsWorld()
{
    return {
        .hand = [this](PlayerId aPlayer) {
            const auto* player = inventory.FindPlayer(aPlayer);
            const auto body = player ? player->body : ActorLife{};
            return BodyHand{body, Eligible(player, body), inventory.CarryingObject(aPlayer)};
        },
        .item = [this](SubjectId aObject) { return inventory.Object(aObject); },
        .actor = [this](SubjectId aId) { return actors.Role(aId); },
        .fallWriter = [this](ActorLife aBody, PlayerId aOwner) { return motion.FallWriter(aBody, aOwner); },
        .follow = [this](const BodyTrack& aTrack, bool aChange) {
            if (aChange && aTrack.latest.phase == BodyPhase::Loose)
                inventory.Moving(aTrack.latest.id.subject, aTrack.latest.action);
            else
                motion.FollowBody(aTrack, aChange);
        },
        .viewer = [this](PlayerId aPlayer) {
            const auto* player = inventory.FindPlayer(aPlayer);
            const auto alive = player ? std::optional{player->alive} : std::nullopt;
            return player && CanViewBodies(alive) ? motion.Position(player->body) : std::nullopt;
        },
    };
}

void Game::Live::PhysicsBetweenFrames(uint64_t aNow)
{
    const auto root = [this](SubjectId aId) { return motion.Current(aId); };
    const auto items = inventory.Status();
    physics.BetweenFrames(loop, copies.View(loop), copies.Sources(loop), root, items->objects,
                          host ? &host->physics : nullptr, aNow);
}
} // namespace Coop
