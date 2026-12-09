#include <catch2/catch.hpp>

#include <core/Delivery.h>
#include <Messages/PhysicsMessages.h>
#include <Messages/TravelMessages.h>

TEST_CASE("A guest sends movement unreliably and movement with actions or a teleport reliably", "[Delivery]")
{
    ReferencesMoveRequest movement;
    movement.Updates[1].UpdatedMovement.Position = glm::vec3(1.f, 2.f, 3.f);
    CHECK(DeliveryOf(movement) == Delivery::kUnreliable);
    movement.Updates[2].UpdatedMovement.Teleported = true;
    CHECK(DeliveryOf(movement) == Delivery::kReliable);
    movement.Updates[2].UpdatedMovement.Teleported = false;
    movement.Updates[2].ActionEvents.emplace_back();
    CHECK(DeliveryOf(movement) == Delivery::kReliable);
    CHECK(DeliveryOf(BodyStatesRequest{}) == Delivery::kUnreliable);
    CHECK(DeliveryOf(PartyTravelRequest{}) == Delivery::kReliableNow);
}
