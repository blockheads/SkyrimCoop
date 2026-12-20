"""The guest changes its face, name and race during a session."""
from contextlib import contextmanager

from .join import base_view, face_view
from ..checks import join
from ..checks.session import differences
from ..common import NORD_VAMPIRE_RACE, RACE_MENU
from ..errors import cleanup
from ..evidence import check, until

NEW_NAME = "Restyled"
# A copy's base is a fresh NPC given its owner's looks (Appearance: name, sex, race, weight, face, tints). Its base
# data, AI data and skills are that NPC's own: the owner's game runs the character, and a copy runs no AI.
OWN_STATS = ("0x2", "0x10", "0x200")


def looks_of(base):
    """The base sections a player can see on the copy."""
    return {flag: sides for flag, sides in base.items() if flag not in OWN_STATS}


@contextmanager
def changing_looks(ctx):
    """The guest's game starts again at the end, with its old looks, and rejoins."""
    check(ctx, "the host shows the guest before the change", dict(visible=bool(ctx.player_copy(""))),
          lambda row: differences(row, {"visible": True}), setup=True)
    load_order = ctx.load_order_file(_game=ctx.guest).read_bytes()
    try:
        yield GuestLooks(ctx)
    finally:
        with cleanup(ctx):
            ctx.restart_client(load_order, dropped=bool(ctx.game_state("client").get("online")))
            ctx.rejoin_client()


class GuestLooks:
    def __init__(self, ctx):
        self.ctx = ctx

    def restyles_in_race_menu(self):
        """New war paint, nose, eyes, hair and name."""
        ctx = self.ctx
        ctx.console_on("client", "showracemenu")
        until(ctx, "[guest] race menu opens", lambda: ctx.race_panel("_SubList2.selectedIndex"),
              lambda index: [] if join.index(index) else [f"selection {index}"], 30, setup=True)
        ctx.styles_character()
        ctx.finishes_race_menu("finishes and names the character again", NEW_NAME)
        until(ctx, "[guest] plays on with the race menu closed",
              lambda: dict(menus=sorted(ctx.menus("client")), input=ctx.takes_input("client")),
              lambda r: differences(r, {"input": True})
              + (["creator still open"] if RACE_MENU in r["menus"] else []), 30)

    def becomes_vampire(self):
        self.ctx.console_on("client", "player.setrace NordRaceVampire")

    def expect_host_sees_new_face(self):
        self._expect_shown("the race menu")

    def expect_host_sees_vampire(self):
        self._expect_shown("the vampire change", race=NORD_VAMPIRE_RACE)

    def _expect_shown(self, stage, race=None):
        ctx = self.ctx

        def read():
            copy = ctx.player_copy("")
            row = dict(visible=bool(copy), name=NEW_NAME, race=race)
            if copy:
                row.update(guest=ctx.player_snapshot("client").get("identity"),
                           host=ctx.actor_snapshot("", copy).get("identity"),
                           base=looks_of(base_view(ctx, copy)), face=face_view(ctx, copy))
            return row

        until(ctx, f"[host] shows the guest's looks after {stage}", read, join.looks_problems, 30)
