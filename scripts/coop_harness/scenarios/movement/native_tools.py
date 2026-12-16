"""The players talk in the chat, then change the hour and the weather and spawn wolves from it, for both games. The guest's
console teaches its own player a word, and places and removes things in the world they share."""
from ...actions.dialogue import frame
from ...actions.native_tools import (
    NewActors, command, connect_in_qasmoke, expect_draft_gone, expect_worlds_agree, guest_console_disables_chest,
    guest_console_places_cheese, guest_console_places_npc, guest_console_teaches, make_it_rain, release_in_chat,
    say_to_party, set_time,
)
from ...common import LYDIA, WORD_FUS


# recorded: 20261203-002726-guest_console_spawns_and_world_sync.jsonl, 8 calls (scripts/check_scenarios.py)
# hand-written: the guest word check comes from MCP session 20261204-164817. Both games start without the
# word. Check again after the routed console work has reached the other game.
NAME = "native-tools"
TAGS = ("console", "dev-commands", "npc", "recorded", "session", "shouts", "time", "ui")
FIXTURE = "loaded"
CELL = "QASmoke"
REQUIREMENTS = ("features/tools:R1", "features/tools:R2", "features/tools:R6", "general/same-on-every-game:R1", "general/same-on-every-game:R2", "general/same-on-every-game:R3")
TESTS = ("test_native_tools",)


def run(ctx):
    connect_in_qasmoke(ctx)
    players_chat(ctx)
    guest_uses_the_console(ctx)
    commands_reach_everyone(ctx)


def players_chat(ctx):
    stamp = frame(ctx, "guest")
    closed = release_in_chat(ctx, "guest")
    expect_draft_gone(ctx, closed)
    say_to_party(ctx, "guest", f"Hello there, wow! {stamp}")
    say_to_party(ctx, "host", f"Welcome! {stamp}")


def guest_uses_the_console(ctx):
    guest_console_teaches(ctx, WORD_FUS)
    guest_console_places_cheese(ctx)
    guest_console_disables_chest(ctx)
    guest_console_places_npc(ctx, LYDIA)
    expect_worlds_agree(ctx)


def commands_reach_everyone(ctx):
    set_time(ctx)
    make_it_rain(ctx, "guest")
    pack = NewActors(ctx)
    command(ctx, "host", "/spawn wolf 2")
    pack.expect_wolves(2)
    command(ctx, "guest", "/spawn wolf")
    pack.expect_wolves(3)
