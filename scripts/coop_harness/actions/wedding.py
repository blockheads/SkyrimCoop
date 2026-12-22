"""A wedding with Ysolda, from the ceremony's quest to the first conversation as a spouse."""
from contextlib import contextmanager

from . import native_followers, native_quests, pickup, population
from .native_quests import SharedQuest
from .pickup import PLAYERS
from ..checks import followers, quests, story
from ..checks.population import players
from ..checks.story import expected
from ..common import HOME_CELL, INSTANCE
from ..errors import cleanup
from ..evidence import check, until

YSOLDA = 0x1A69A
WEDDING, WEDDING_STORY = 0x7404E, 0x75CC0  # the ceremony's quest and the story event that starts it
MARRIED_LIFE = 0x21382  # started by the ceremony for the new spouse
SPOUSE = 0  # her role in both quests
MARRIED, HOME_CHOSEN = 100, 20
LOVER = 4  # the highest relationship rank
LIVE_AT_HERS, COOK_FOR_ME = 0xC57DF, 0xC6446
TEMPLE = "RiftenTempleofMara"
EVERYONE_INSIDE = 10  # set by the quest's own timer on the day: its fragment starts the ceremony's scene (74791)
ALTAR_WALK = 0xFF7F0  # MarriageWeddingPlayerTraveltoAltarPackage, the scene's package for its player
MARAMAL, I_DO = 0x19DD5, 0x75C9D  # the priest and the vow he asks for in his forced conversation
WALKED = 50  # the altar is 90 to 140 units from where a player enters the temple (20261220-111212)
# Where both players entered in the passing runs (20261220-112856, -113828); a coc can land at the altar instead.
DOOR = [-1356.0, 218.0, 64.0]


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


@contextmanager
def ceremony_at_the_temple(ctx):
    """The wedding announced for Ysolda with the party standing in the Temple of Mara. Of every scene in the game's
    data only this one and the cart ride give the player a package (the walk to the altar, FF7F0)."""
    population.fresh(ctx, TEMPLE)
    pickup.connect(ctx)
    population.census(ctx, "both players stand in the temple", lambda h, g: players(h, g, 1, 2), timeout=20, setup=True)
    ceremony = Ceremony(ctx)
    native_quests.read(ctx, WEDDING, arm=True)
    try:
        ctx.script_call("host", "Keyword", "SendStoryEvent", [None, {"form": YSOLDA}, None, 0, 0], on=WEDDING_STORY)
        ceremony.quest.expect("the wedding is announced", lambda rows: quests.settled(rows, 0), setup=True)
        yield ceremony
    finally:
        with cleanup(ctx):
            native_followers.close(ctx)
        native_quests.read(ctx, WEDDING, stop=True)


class Ceremony:
    """The ceremony's scene: its player walks to the altar on a package, and is let go for the vows."""

    def __init__(self, ctx):
        self.ctx = ctx
        self.quest = SharedQuest(ctx, "RelationshipMarriageWedding", WEDDING)
        self.entered = None

    def cast(self):
        return (self.ctx.player_snapshot("host").get("ai_state") or {}).get("scene")

    def walks(self):
        return {who: (self.ctx.player_snapshot(who).get("ai") or {}).get("running_package") for who in PLAYERS}

    def places(self):
        return {who: self.ctx.my_position(who) for who in PLAYERS}

    def everyone_comes_in(self):
        """The quest's own script brings the wedding party in, as its timer does on the day."""
        for who in PLAYERS:
            self.ctx.put_player(INSTANCE[who], DOOR)
        self.entered = self.places()
        native_quests.world_script_sets_stage(self.ctx, "host", WEDDING, EVERYONE_INSIDE)
        until(self.ctx, "the ceremony's scene casts the host's player", self.cast, lambda scene: story.changed(scene, 0), 60)

    def expect_both_walk_to_the_altar(self):
        until(self.ctx, "the guest runs the host player's walk to the altar", self.walks, story.scene_packages, 60)

    def expect_both_let_go_for_the_vows(self):
        until(self.ctx, "the scene lets both players go for the vows", self.walks,
              lambda rows: story.scene_packages(rows, released=True), 120)
        check(self.ctx, "both players walked to the altar", dict(entered=self.entered, now=self.places()),
              lambda row: story.walked(row, WALKED))

    def host_says_the_vows(self):
        """The priest's question holds both players in his conversation until one of them answers."""
        native_followers.pick_line(self.ctx, "host", MARAMAL, I_DO)
        until(self.ctx, "the priest lets both players go after the vow",
              lambda: {who: self.ctx.dialogue(who) for who in PLAYERS}, followers.closed, 60)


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
