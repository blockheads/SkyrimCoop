"""A wedding with Ysolda, from the ceremony's quest to the first conversation as a spouse."""
from contextlib import contextmanager

from . import native_followers, native_quests, population
from .native_quests import SharedQuest
from .pickup import PLAYERS
from ..checks import followers, quests
from ..checks.story import expected
from ..common import HOME_CELL
from ..errors import cleanup
from ..evidence import check, until

YSOLDA = 0x1A69A
WEDDING, WEDDING_STORY = 0x7404E, 0x75CC0  # the ceremony's quest and the story event that starts it
MARRIED_LIFE = 0x21382  # started by the ceremony for the new spouse
SPOUSE = 0  # her role in both quests
MARRIED, HOME_CHOSEN = 100, 20
LOVER = 4  # the highest relationship rank
LIVE_AT_HERS, COOK_FOR_ME = 0xC57DF, 0xC6446


@contextmanager
def wedding_day(ctx):
    """A single Ysolda beside both players, with the wedding announced by the story event her courtship ends in."""
    population.fresh(ctx, HOME_CELL)
    copy = native_quests.guest_speaker(ctx, YSOLDA)
    wedding = Wedding(ctx, {"host": YSOLDA, "guest": copy})
    try:
        check(ctx, "she is nobody's lover yet", wedding.ranks(), quests.unmarried, setup=True)
        native_quests.read(ctx, WEDDING, arm=True)
        ctx.script_call("host", "Keyword", "SendStoryEvent", [None, {"form": YSOLDA}, None, 0, 0], on=WEDDING_STORY)
        wedding.ceremony.expect("the wedding is hers", lambda rows: quests.about(rows, SPOUSE, wedding.ysolda), setup=True)
        yield wedding
    finally:
        with cleanup(ctx):
            native_followers.close(ctx)
        native_quests.read(ctx, WEDDING, stop=True)


class Wedding:
    def __init__(self, ctx, ysolda):
        self.ctx, self.ysolda = ctx, ysolda
        self.ceremony = SharedQuest(ctx, "RelationshipMarriageWedding", WEDDING)
        self.marriage = SharedQuest(ctx, "RelationshipMarriageFIN", MARRIED_LIFE)

    def ranks(self):
        """What she is to each game's own player."""
        return {who: self.ctx.player_command(who, {"cmd": "relationship_rank", "actor": form, "other": 0x14}).get("result")
                for who, form in self.ysolda.items()}

    def ceremony_ends(self):
        """The ceremony's own script marries them, in the host's story. A guest's game cannot set a shared stage
        (native-quests: a guest's world script is ignored), so the guest earns its part with a picked line below."""
        native_quests.world_script_sets_stage(self.ctx, "host", WEDDING, MARRIED)

    def expect_party_married(self):
        until(self.ctx, "Ysolda is both players' lover", self.ranks,
              lambda row: [p for who in PLAYERS for p in expected(row[who], LOVER, f"{who} rank")], 15)
        self.marriage.expect("married life starts with her on both games",
                             lambda rows: quests.about(rows, SPOUSE, self.ysolda))

    def guest_moves_in_with_her(self):
        """She first asks where to live, and the conversation ends on the answer."""
        self.ctx.activate_on("guest", self.ysolda["guest"])
        native_followers.pick_line(self.ctx, "guest", self.ysolda["guest"], LIVE_AT_HERS)
        self.marriage.expect("both journals have the home settled",
                             lambda rows: quests.settled(rows, HOME_CHOSEN))
        native_followers.close(self.ctx)

    def expect_spouse_lines(self, who):
        """Only a spouse can be asked to cook."""
        speaker = self.ysolda[who]
        self.ctx.activate_on(who, speaker)
        until(self.ctx, f"[{who}] can ask her to cook", lambda: self.ctx.dialogue(who),
              lambda state: followers.offers(state, speaker, COOK_FOR_ME, None), 15)
        native_followers.close(self.ctx)
