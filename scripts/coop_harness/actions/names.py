"""What both games call every character, through a session that changes most of them (docs/re/systems/names.md)."""
from contextlib import contextmanager

from . import combat
from ..checks import names as rules
from ..checks.session import differences
from ..common import BANNERED_MARE, RACE_MENU
from ..errors import cleanup
from ..evidence import until

# dunBlindCliffQST's alias Petra renames whoever fills it. Hulda keeps the Bannered Mare.
BLIND_CLIFF_QUEST, PETRA_ALIAS, HULDA = 0x39B3B, 2, 0x1A66E


@contextmanager
def party_names(ctx):
    """The guest's game starts over afterwards with the character it had."""
    load_order = ctx.load_order_file(_game=ctx.game("guest")).read_bytes()
    try:
        yield PartyNames(ctx)
    finally:
        with cleanup(ctx):
            ctx.unstage()
        with cleanup(ctx):
            ctx.restart_client(load_order, dropped=bool(ctx.game_state("guest").get("online")))
            ctx.rejoin_client()
        with cleanup(ctx):
            ctx.forget_scene()


class PartyNames:
    def __init__(self, ctx):
        self.ctx = ctx
        self.guest_name = None
        # A party panel fades when nothing happens. These were just woken and have to show the name.
        self.awake = ()

    def party_goes_to_the_bannered_mare(self):
        self.ctx.go_far("", f"coc {BANNERED_MARE}")
        self.ctx.arrives_with_party("client", 3000.0)
        self.awake = ()

    def quest_calls_hulda_petra(self):
        """The quest runs on the host alone."""
        self.ctx.player_command("host", {"cmd": "quest_force_alias", "quest": BLIND_CLIFF_QUEST, "alias": PETRA_ALIAS,
                                         "ref": HULDA, "parent": 0})

    def guest_rejoins(self):
        self.ctx.disconnect_client()
        self.ctx.rejoin_client()
        self.awake = ("host", "guest")

    def guest_renames_character(self, before):
        """Through the race menu and its name box."""
        ctx = self.ctx
        self.guest_name = "Björn" if before != "Björn" else "Björk"
        ctx.console_on("guest", "showracemenu")
        until(ctx, "[guest] the race menu opens", lambda: ctx.race_panel("_SubList2.selectedIndex"),
              lambda index: [], 30)
        ctx.finishes_race_menu(what="names the character again", name=self.guest_name)
        until(ctx, f"[guest] plays on as {self.guest_name}",
              lambda: dict(creating=RACE_MENU in ctx.menus("guest", required=True), plays=ctx.takes_input("guest"),
                           name=ctx.player_record("guest").get("name")),
              lambda row: differences(row, dict(creating=False, plays=True, name=self.guest_name)), 15)
        self.awake = ("host",)

    def host_saves_and_loads(self):
        self.ctx.host_loads_party(quick=False)
        self.awake = ()

    def guest_dies(self):
        self.ctx.console_on("guest", "player.kill")
        combat.wait_down(self.ctx, "guest", "[guest] is down", 15)
        self.awake = ("host",)

    def guest_respawns(self):
        combat.wait_down(self.ctx, "guest", "[guest] respawns", 60, down=False)

    def expect_same_on_both_games(self, seconds=15):
        """Every character, copy, NPC, roster and visible panel. A renamed guest keeps its new name."""
        names = until(self.ctx, "both games show the same names", self.ctx.party_names,
                      lambda row: rules.agree(row, panels=self.awake, guest=self.guest_name), seconds)
        return names["guest"]["character"]

    def expect_hulda_called_petra(self):
        until(self.ctx, "both games call Hulda Petra", self.ctx.party_names,
              lambda names: rules.npc_named(names, HULDA, "Petra"), 10)
