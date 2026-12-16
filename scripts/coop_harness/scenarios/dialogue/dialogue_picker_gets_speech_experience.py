"""What a player earns and pays in a conversation is its own.

The player who persuades Ungrien gains the Speech experience, and the other none. The guest alone gets Amren's
training menu, the level it buys and the bill.
"""
from ...actions.lessons import amren_the_trainer, ungrien_to_persuade


# hand-written: both characters' skills are set and compared before and after each line
NAME = "dialogue-picker-gets-speech-experience"
TAGS = ("dialogue", "spawn")
FIXTURE = "baseline"
REQUIREMENTS = ("party/each-players-own:R5", "party/each-players-own:R2", "party/who-the-player-is:R2", "party/each-players-own:R8", "party/each-players-own:R4", "features/dialogue:R5")
TESTS = ("test_dialogue_evidence", "test_dialogue_drives")


def run(ctx):
    persuasion_is_its_pickers(ctx, "guest")
    persuasion_is_its_pickers(ctx, "host")
    lesson_is_the_guests(ctx)


def persuasion_is_its_pickers(ctx, picker):
    with ungrien_to_persuade(ctx, picker) as (ungrien, player, other):
        other.stands_far()
        before = ungrien.skills()
        player.talks()
        ungrien.persuaded_by(player)
        ungrien.expect_only_picker_learns(player, before)


def lesson_is_the_guests(ctx):
    with amren_the_trainer(ctx) as amren:
        amren.host.stands_far()
        amren.guest.talks()
        before = amren.progress()
        amren.guest_asks_for_training()
        amren.expect_host_stays_out()
        amren.guest_buys_lesson()
        after = amren.expect_only_guest_trained(before)
        amren.guest_closes_training()
        amren.expect_guest_can_choose()

        amren.guest_asks_for_training()
        amren.guest_closes_training()
        amren.expect_guest_can_choose()
        amren.expect_no_free_lesson(after)
        amren.party_leaves()
