"""Bodies the players loot, raise and drag. The host owns an NPC's, each player its own."""
from contextlib import contextmanager

from .actors import host_npc, session_copy_reading
from .combat import dead_on_both, finished_dying, party_held_in_combat, pelvis, player_copy, wait_down
from .inventory import guest_record, open_menus
from .magic import status
from .menus import CONTAINER, close
from .physics import GAMES, discard
from ..checks import corpses, fights
from ..checks.combat import expected
from ..checks.inventory import counts
from ..common import INSTANCE, SWEETROLL, WOLF
from ..errors import cleanup
from ..evidence import until

BELETHOR, DRAUGR = "00013BA1", "000E9895"
CLOTHES, CLOTHES_NAME = 0x261C0, "Clothes"
ASH_PILE = 0x1B


class Corpse:
    """An NPC the host's game killed, and the copy that died with it on the guest's."""

    def __init__(self, ctx, npc, session, copy):
        self.ctx, self.npc, self.session, self.copy = ctx, npc, session, copy

    def kill(self):
        self.ctx.console_on("host", f"{self.npc:X}.kill")

    def expect_dead_on_both(self):
        dead_on_both(self.ctx, self.npc, self.copy)


@contextmanager
def slain(ctx, base, **options):
    with host_npc(ctx, base, **options) as forms:
        yield Corpse(ctx, *forms)


class Loot:
    """Belethor's bag. The guest takes the clothes he wears, held apart from the rest of it."""

    def __init__(self, ctx, corpse):
        self.ctx, self.corpse, self.before = ctx, corpse, None

    def clothes(self):
        item_count = self.ctx.item_count
        return dict(corpse=item_count("host", self.corpse.npc, CLOTHES), copy=item_count("guest", self.corpse.copy, CLOTHES),
                    guest=item_count("guest", 0x14, CLOTHES), record=guest_record(self.ctx, CLOTHES),
                    host=item_count("host", 0x14, CLOTHES))

    def guest_takes_clothes(self):
        """The menu stays open after the take."""
        self.before = until(self.ctx, "both games show the clothes on the body", self.clothes,
                            lambda row: counts(row, dict(corpse=1, copy=1)), 5, setup=True)
        self.ctx.loot("client", self.corpse.copy, CLOTHES_NAME)

    def expect_only_guest_gains_clothes(self):
        before = self.before
        wanted = dict(corpse=0, copy=0, guest=before["guest"] + 1, record=before["record"] + 1, host=before["host"])
        until(self.ctx, "the clothes moved from the body to the guest", self.clothes, lambda row: counts(row, wanted), 10)

    def expect_open_list_shows_them_once(self):
        until(self.ctx, "the open list shows the clothes once, as the guest's",
              lambda: dict(menus=open_menus(self.ctx, "client"), entries=self.ctx.menu_entries("client")),
              lambda row: fights.listed_once(row, CLOTHES_NAME), 3)


@contextmanager
def slain_merchant(ctx):
    """Belethor, dead in the clothes he wears, with three sweet rolls in his bag."""
    with slain(ctx, BELETHOR, restrained=True) as corpse:
        ctx.console_on("host", f"{corpse.npc:X}.additem {SWEETROLL:X} 3")
        # The host's Belethor: a guest's copy is filled from it when the guest opens the body (HostHolders).
        until(ctx, "the merchant carries the sweet rolls on the host", lambda: ctx.item_count("host", corpse.npc, SWEETROLL),
              lambda count: expected(count, 3, "sweet rolls"), 5, setup=True)
        corpse.kill()
        corpse.expect_dead_on_both()
        finished_dying(ctx, corpse.copy, "client")
        try:
            yield Loot(ctx, corpse)
        finally:
            with cleanup(ctx):
                close(ctx, "client", CONTAINER)


class Zombie(Corpse):
    """A draugr the host's player raises. It serves the host until the spell ends or it is killed."""

    def host_raises(self):
        for who, body in (("host", self.npc), ("guest", self.copy)):
            self.ctx.turn_to(INSTANCE[who], face=body)
        self.ctx.reanimate(self.npc)
        # A raised body is a new life: the guest retires the dead body's copy and shows a new one (ComparePopulation);
        # the reads that follow find it by session (bodies).

    def host_walks_off(self):
        self.ctx.turn_to("", yaw=0)
        self.ctx.hold_key("", "W", 4.0)

    def guest_rejoins(self):
        self.ctx.rejoin_client()
        self.copy = self.ctx.copy_of("client", self.session)
        until(self.ctx, "the spell still holds the host's zombie up", lambda: self.bodies()["host"],
              lambda row: expected(row["life"], corpses.REANIMATED, "life state"), 3, setup=True)

    def bodies(self):
        rows = {}
        for who in ("host", "guest"):
            state, form = status(self.ctx, INSTANCE[who]), self.npc
            if who == "guest":
                current = session_copy_reading(self.ctx, "client", self.session, "has_3d")
                if current["problems"]:
                    rows[who] = dict(problem="zombie: " + ", ".join(current["problems"]))
                    continue
                self.copy = form = current["form"]
            actor = (state.get("world") or {}).get(str(form)) or {}
            rows[who] = dict(dead=(actor.get("state") or {}).get("dead"),
                             life=((actor.get("mod") or {}).get("runtime") or {}).get("life_state"),
                             position=(actor.get("placement") or {}).get("position"))
        return rows

    def expect_up_on_both(self):
        until(self.ctx, "the zombie is up and alive on both games", self.bodies, corpses.raised, 10)

    def expect_follows_host(self):
        def read():
            world = status(self.ctx, "").get("world") or {}
            return {who: ((world.get(str(form)) or {}).get("placement") or {}).get("position")
                    for who, form in (("host", 0x14), ("zombie", self.npc))}

        # It stops 250 to 320 behind its caster.
        until(self.ctx, "the zombie catches up with the host", read, lambda row: corpses.near(row, 400), 15)

    def expect_stands_in_one_place(self):
        until(self.ctx, "both games show the zombie in one place", self.bodies, lambda rows: corpses.together(rows, 60), 5)

    def turns_to_ash(self):
        self.kill()
        self.expect_dead_on_both()
        ash_piles(self.ctx, "the zombie leaves")


def ash_piles(ctx, what):
    """The ash piles standing in each game, once each has one."""
    def standing():
        return {game: [ref for ref, row in ctx.world_state(game).items() if row.get("base") == ASH_PILE and row.get("has_3d")]
                for game in GAMES}

    return until(ctx, f"{what} an ash pile in each game", standing, corpses.in_each_game, 10, setup=True)


@contextmanager
def slain_draugr(ctx):
    """A dead draugr on the stage, for the host to raise and turn to ash. The guest stands south of the host and both can
    see it."""
    with host_npc(ctx, DRAUGR) as forms:
        corpse = Zombie(ctx, *forms)
        ctx.place_before("client", player_copy(ctx, "client"), 200, bearing=180)
        corpse.kill()
        corpse.expect_dead_on_both()
        yield corpse
    # Its pile goes with it, but the raise ends too and the spell's script leaves another. Rays stop on one, and the next
    # scenario's player stands in it.
    for game, refs in ash_piles(ctx, "the removed draugr's raise leaves").items():
        for ref in refs:
            discard(ctx, game, ref)


class DraggedCorpse:
    """The host's dead NPC. The guest holds it by its copy."""

    def __init__(self, ctx, npc, copy):
        self.ctx, self.npc, self.copy, self.before = ctx, npc, copy, None

    def drag_back(self):
        ctx, self.before = self.ctx, pelvis(self.ctx, "", self.npc)
        ctx.go_to("client", self.copy, 70.0)
        ctx.turn_to("client", face=self.copy)
        ctx.turn_to("client", pitch=70)
        ctx.grab("client", self.copy)
        try:
            ctx.carry("client", self.copy, ["back"], 2)
        finally:
            with cleanup(ctx):
                ctx.hold_key("client", "e", 0.1)

    def expect_lies_the_same(self):
        """Bone by bone, once the host's body has come to rest."""
        self.ctx.ragdoll_lies_as_owner(owner="", actor=self.npc, other="client", copy=self.copy)

    def expect_owner_body_moved(self):
        until(self.ctx, "the host's own body moved with the drag",
              lambda: dict(before=self.before, after=pelvis(self.ctx, "", self.npc)),
              lambda row: corpses.pulled(row, 50), 3)


class DeadPlayer:
    """A player's body, which the other player holds by its copy."""

    def __init__(self, ctx, *, victim, dragger):
        self.ctx, self.victim, self.dragger = ctx, victim, dragger

    def drag_back_and_compare(self):
        """Both bodies lie the same before and after, and the victim's own went at least half as far as the copy."""
        self.ctx.drags_dead_player(INSTANCE[self.dragger])

    def expect_stays_down(self):
        until(self.ctx, f"the {self.victim} stays down while the party fights",
              lambda: self.ctx.death_state(INSTANCE[self.victim]).get("down"),
              lambda down: expected(down, True, "down"), 2)


@contextmanager
def slain_wolf(ctx):
    with slain(ctx, WOLF, restrained=True) as corpse:
        corpse.kill()
        corpse.expect_dead_on_both()
        yield DraggedCorpse(ctx, corpse.npc, corpse.copy)


@contextmanager
def slain_player(ctx, *, victim, killer):
    """The killer's sword fells the other player, who stays down while the party fights."""
    try:
        with party_held_in_combat(ctx, INSTANCE[killer]):
            ctx.kill_player(attacker=INSTANCE[killer])
            yield DeadPlayer(ctx, victim=victim, dragger=killer)
    finally:
        with cleanup(ctx):
            wait_down(ctx, INSTANCE[victim], f"the {victim} comes back once the fight is over", 30, False)
