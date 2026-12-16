"""Lydia starts a conversation with the party herself, whatever the players are doing."""
from contextlib import contextmanager

from . import dialogue as talk
from .inventory import open_menus, wait_menu
from .talks import Speaker, speaker
from ..checks import dialogue as rules
from ..common import ESCAPE_KEY, HULDA, LYDIA, TAB_KEY
from ..errors import cleanup
from ..evidence import check, until

JOURNAL = "Journal Menu"


class Greeter(Speaker):
    def greets_party(self):
        check(self.ctx, "Lydia starts to greet the party", self.ctx.force_greet("host", self.npc),
              lambda started: rules.expect("started", started, True))

    def expect_new_conversation(self, after=None):
        """Both menus show Lydia in a conversation of her own, one list and no journal. Returns its step."""
        def read():
            menus = open_menus(self.ctx, "host")
            return dict(journal=JOURNAL in menus if menus is not None else None, **talk.pair(self.ctx))

        rows = until(self.ctx, "Lydia's own conversation is on both games", read,
                     lambda row: rules.switched(row, self.npc, self.copy, after["id"] if after else 0), 15)
        self.expect_same_list()
        return rows["host"]["shared"]

    def host_opens_journal(self):
        self.ctx.tap_key("host", ESCAPE_KEY)
        self.wait_journal(True)

    def wait_journal(self, opened):
        wait_menu(self.ctx, "host", JOURNAL, opened, 5,
                  description=f"the host's journal is {'open' if opened else 'closed'}")


@contextmanager
def lydia_and_hulda(ctx):
    """Both NPCs on the stage. A journal left open closes first."""
    with speaker(ctx, LYDIA, Greeter) as lydia, speaker(ctx, HULDA) as hulda:
        try:
            yield lydia, hulda
        finally:
            with cleanup(ctx):
                if JOURNAL in ctx.menus("host", required=True):
                    ctx.tap_key("host", TAB_KEY)
                    lydia.wait_journal(False)
