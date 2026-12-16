"""The guest puts Red Eagle's sword in the stone, which opens the secret door, then takes it back and the door closes.

The sword leaves and returns to the guest alone. The staff in the guest's bag never jumps into its copy's hand."""
from ...actions.objects import sword_door


# hand-written: the copy's hands need every equip event between the two activations
NAME = "sword-box-asks-client"
TAGS = ("cells", "inventory", "objects", "scripts")
FIXTURE = "baseline"
REQUIREMENTS = ("party/who-the-player-is:R1", "party/who-the-player-is:R2", "general/once:R1", "general/same-on-every-game:R2")
TESTS = ("test_world_evidence",)


def run(ctx):
    with sword_door(ctx) as door:
        door.guest_puts_sword_in()
        door.expect_open()
        door.expect_sword_in_stone()
        door.expect_guest_has_sword(False)
        door.expect_staff_never_equipped()

        door.guest_takes_sword_back()
        door.expect_closed()
        door.expect_empty_box()
        door.expect_guest_has_sword(True)
        door.expect_staff_never_equipped()
