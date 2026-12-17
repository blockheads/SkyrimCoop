"""What story scripts do to each player's controls, screen and body."""
from contextlib import contextmanager

from .native_tools import guest_chat_marker
from .pickup import PLAYERS
from ..checks import story
from ..checks.story import expected, present
from ..common import (
    ALL_CONTROLS, FADE_TO_BLACK_IMOD, GIVE_CONTROLS, MONK_INTRO_IMOD, MONK_LOOP_IMOD, MONK_OUTRO_IMOD, MONK_SCENE_QUEST,
    TAKE_CONTROLS,
)
from ..errors import Inconclusive, cleanup
from ..evidence import check, until

CUTSCENE_CONTROLS = 0xFFFFFABE  # what TAKE_CONTROLS leaves enabled


@contextmanager
def cutscene(ctx):
    """A quest script on the host that can take the party's controls. Everyone has them back afterwards."""
    scene = Cutscene(ctx)
    try:
        yield scene
    finally:
        with cleanup(ctx):
            if ctx.game_state("guest").get("online") is False:
                ctx.rejoin_client()
        with cleanup(ctx):
            scene.gives_controls_back()
            scene.expect_controls_returned(*PLAYERS)


class Cutscene:
    def __init__(self, ctx):
        self.ctx = ctx

    def takes_controls(self):
        self.ctx.script_call("host", "Game", "DisablePlayerControls", TAKE_CONTROLS)

    def gives_controls_back(self):
        self.ctx.script_call("host", "Game", "EnablePlayerControls", GIVE_CONTROLS)

    def guest_leaves_the_party(self):
        self.ctx.disconnect_client()

    def expect_controls_taken(self):
        for who in PLAYERS:
            expect_controls(self.ctx, who, CUTSCENE_CONTROLS)

    def expect_controls_returned(self, *players):
        for who in players:
            expect_controls(self.ctx, who, ALL_CONTROLS)


def expect_controls(ctx, who, mask):
    until(ctx, f"[{who}] controls are {mask:X}", lambda: ctx.screen(who), lambda row: story.controls(row, mask), 5)


@contextmanager
def personal_moment(ctx, who):
    """The player's own script takes their controls and fades their screen, as fishing or a shrine does."""
    try:
        ctx.player_script_call(who, "Game", "DisablePlayerControls", TAKE_CONTROLS)
        ctx.player_script_call(who, "ImageSpaceModifier", "Apply", [1.0], on=FADE_TO_BLACK_IMOD)
        until(ctx, f"[{who}] loses controls and fades", lambda: ctx.screen(who),
              lambda row: story.moment(row, True, ALL_CONTROLS, FADE_TO_BLACK_IMOD), 5)
        yield
        ctx.player_script_call(who, "ImageSpaceModifier", "Remove", [], on=FADE_TO_BLACK_IMOD)
        ctx.player_script_call(who, "Game", "EnablePlayerControls", GIVE_CONTROLS)
        expect_controls(ctx, who, ALL_CONTROLS)
    finally:
        # Each player's own give-back stays out of the other's next moment.
        for player in PLAYERS:
            with cleanup(ctx):
                ctx.player_script_call(player, "ImageSpaceModifier", "Remove", [], on=FADE_TO_BLACK_IMOD)
            with cleanup(ctx):
                ctx.player_script_call(player, "Game", "EnablePlayerControls", GIVE_CONTROLS)


def expect_moment_stays_with(ctx, who):
    """Read the other screen as soon as it receives the marker sent after the moment."""
    other = "guest" if who == "host" else "host"
    if who == "guest":
        guest_chat_marker(ctx)
        screen = ctx.screen(other)
    else:
        screen = ctx.screen_marker(who, other)
    check(ctx, f"[{other}] keeps controls and screen", screen,
          lambda row: story.moment(row, False, ALL_CONTROLS, FADE_TO_BLACK_IMOD))


@contextmanager
def monks_scene(ctx):
    """The College monks' vision, a quest whose stages paint the party's screens."""
    for who in PLAYERS:
        until(ctx, f"[{who}] no shake yet", lambda: ctx.screen(who), lambda row: story.shake(row, False), 5, setup=True)
    try:
        yield MonksScene(ctx)
    finally:
        for image in (FADE_TO_BLACK_IMOD, MONK_INTRO_IMOD, MONK_LOOP_IMOD, MONK_OUTRO_IMOD):
            with cleanup(ctx):
                ctx.script_call("host", "ImageSpaceModifier", "Remove", [], on=image)
        for who in PLAYERS:
            with cleanup(ctx):
                until(ctx, f"[{who}] screen clears", lambda: ctx.screen(who),
                      lambda row: expected(row.get("imods"), [], "image modifiers"), 5)
        with cleanup(ctx):
            ctx.console_on("host", "resetquest MG04MonkSceneQuest")
            ctx.client_quest_matches(MONK_SCENE_QUEST, "the monks' scene is reset")


class MonksScene:
    def __init__(self, ctx):
        self.ctx = ctx

    def host_shakes_own_camera(self):
        self.ctx.player_script_call("host", "Game", "ShakeCamera", [None, 0.5, 2.0])
        until(self.ctx, "the host's own script shakes its camera", lambda: self.ctx.screen("host"),
              lambda row: story.shake(row, True), 5)

    def expect_shake_stays_with_host(self):
        """The party's fade, sent later, reaches a guest whose camera is still."""
        self.ctx.script_call("host", "ImageSpaceModifier", "Apply", [1.0], on=FADE_TO_BLACK_IMOD)
        faded = self._shows("guest", FADE_TO_BLACK_IMOD, 5)
        check(self.ctx, "the guest does not share the host's shake", faded, lambda row: story.shake(row, False))
        self.ctx.script_call("host", "ImageSpaceModifier", "Remove", [], on=FADE_TO_BLACK_IMOD)

    def starts(self):
        self.ctx.player_command("host", {"cmd": "quest_allow_rerun", "quest": MONK_SCENE_QUEST})
        self.ctx.script_call("host", "Quest", "Start", [], on=MONK_SCENE_QUEST)

    def expect_vision_on_both_screens(self):
        for who in PLAYERS:
            self._shows(who, MONK_LOOP_IMOD, 10)

    def host_ends_it(self):
        """The host's own script sets the stage that ends the vision."""
        self.ctx.player_script_call("host", "Quest", "SetCurrentStageID", [200], on=MONK_SCENE_QUEST)

    def expect_ending_on_both_screens(self):
        for who in PLAYERS:
            self._shows(who, MONK_OUTRO_IMOD, 5)

    def _shows(self, who, image, seconds):
        return until(self.ctx, f"[{who}] scene image {image:X} appears", lambda: self.ctx.screen(who),
                     lambda row: present(row.get("imods"), image, "image modifiers"), seconds)


class Knockdown:
    """A quest script on the host that plays an animation on the guest's character."""

    def __init__(self, ctx):
        self.ctx, self.down = ctx, False
        self.character = {"form": ctx.client_on_host()}

    def falls(self):
        self.down = True
        self._plays("BleedOutStart")

    def gets_up(self):
        self._plays("BleedOutStop")
        self.down = False

    def _plays(self, animation):
        self.ctx.script_call("host", "Debug", "SendAnimationEvent", [self.character, animation])


@contextmanager
def guest_in_a_story(ctx):
    """A guest whose character a quest can knock down. It always gets up again."""
    expect_knocked_down(ctx, setup=True)
    guest = Knockdown(ctx)
    try:
        yield guest
    finally:
        if guest.down:
            with cleanup(ctx):
                guest.gets_up()
                expect_knocked_down(ctx)


def bleeding(ctx):
    rows = {}
    for who in PLAYERS:
        reply = ctx.player_command(who, {"cmd": "graph_bool", "actor": 0x14, "names": ["IsBleedingOut"]})
        if reply.get("missing") != []:
            raise Inconclusive(f"[{who}] unreadable IsBleedingOut")
        rows[who] = (reply.get("values") or {}).get("IsBleedingOut")
    return rows


def expect_knocked_down(ctx, *players, setup=False):
    """Only the named players are on their knees."""
    until(ctx, f"{' and '.join(players) or 'nobody'} bleeding out", lambda: bleeding(ctx),
          lambda row: story.knocked_down(row, *players), 5, setup=setup)
