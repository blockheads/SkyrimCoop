"""One trip through a dungeon's dangers: a plate, two wolves, a chest and a quest, each done by one player."""
from contextlib import contextmanager

from .combat import comes_to_rest, heading, npc_health, strike_wolf
from .inventory import wait_count
from .journeys import PLAYER, Bags, actor_copy, carried, close_menu, expect_host_menu_closed, faded_in, restore_carried, restore_items
from .magic import reading
from .native_quests import journals, world_script_sets_stage
from .physics import place_before
from .routes import PartyTrip
from .travel import forward, starting_cell
from ..checks import chest, combat, inventory, quests, travel
from ..checks.inventory import equals
from ..checks.session import differences
from ..common import (
    FIREBOLT, GOLD, HOME_CELL, KOLBJORN_CELL, KOLBJORN_PLATE, LUTE_QUEST, MELEE_GAP, POSITION_TOLERANCE,
    RIGHT_HAND, SMALL_CHEST, SPELL_GAP, SWEETROLL, WOLF,
)
from ..errors import cleanup
from ..evidence import check, until
from ..objects import GodMode


@contextmanager
def dungeon_trip(ctx):
    """Both players go home afterwards with their own items, the chest refilled as it was and Finn's Lute reset."""
    home = starting_cell(ctx, "host")
    stock, bags = ctx.container_items("host", SMALL_CHEST), carried(ctx)
    knew_firebolt = ctx.has_spell("guest", PLAYER, FIREBOLT)
    try:
        yield DungeonTrip(ctx)
    finally:
        close_menu(ctx, "ContainerMenu")
        for who in travel.PLAYERS:
            with cleanup(ctx):
                if (ctx.player_snapshot(who).get("state") or {}).get("weapon_drawn"):
                    ctx.sheathe(who)
        with cleanup(ctx):
            # Only what the trip taught: a run that stopped before the spell step leaves nothing to remove.
            if not knew_firebolt and ctx.has_spell("guest", PLAYER, FIREBOLT):
                ctx.console_on("guest", f"player.removespell {FIREBOLT:08X}")
        restore_carried(ctx, bags)
        with cleanup(ctx):
            if ctx.player_cell("host") != home:
                ctx.both_go(HOME_CELL)
        with cleanup(ctx):
            restore_items(ctx, "host", SMALL_CHEST, f"{SMALL_CHEST:X}", stock)
        with cleanup(ctx):
            ctx.console_on("host", "resetquest BardsCollegeLute")
            ctx.client_quest_matches(LUTE_QUEST, "Finn's Lute reset in cleanup")


class DungeonTrip(PartyTrip):
    def go_home(self):
        self.go_to(HOME_CELL)

    # The pressure plate

    def go_to_barrow(self):
        self.go_to(KOLBJORN_CELL)
        check(self.ctx, "the plate starts raised", {who: self.ctx.plate_state(who) for who in travel.PLAYERS},
              lambda row: differences(row, dict(host="waiting", guest="waiting")), setup=True)

    def guest_crosses_plate(self):
        """The guest holds Forward while the host's plate goes down and comes up again."""
        place_before(self.ctx, "guest", KOLBJORN_PLATE, 150)
        with forward(self.ctx, "guest"):
            for phase in ("intrigger", "waiting"):
                until(self.ctx, f"the host's plate enters {phase} as the guest crosses", lambda: self.ctx.plate_state("host"),
                      lambda state: equals(state, phase, "plate state"), 10)

    def expect_guest_plate_quiet(self):
        """Only the host's game runs the plate's script."""
        check(self.ctx, "the guest's plate stayed raised", self.ctx.plate_state("guest"),
              lambda state: equals(state, "waiting", "plate state"))

    def expect_together(self):
        self.ctx.players_together("after the pressure plate")

    # The wolves

    @contextmanager
    def wolf(self, *, sweet_rolls=0):
        """A wolf held still before the host. It is gone afterwards, even if the fight fails."""
        npc, _, copy = self.ctx.spawn_host_npc(WOLF, restrained=True)
        try:
            wolf = DungeonWolf(self.ctx, npc, copy)
            if sweet_rolls:
                wolf.carries(sweet_rolls)
            faded_in(self.ctx, copy, "the wolf")
            yield wolf
        except BaseException:
            with cleanup(self.ctx):
                self.ctx.remove_host_npc(npc)
            raise
        # Removing it compares every copy with its owner first, so a desync here fails the trip.
        self.ctx.remove_host_npc(npc)

    # The chest and the bags

    def bags(self):
        return Bags(self.ctx, SWEETROLL, GOLD)

    def fill_chest(self, *, sweet_rolls, gold):
        """Add to the chest. Returns all the gold in it, which Take All empties too."""
        ctx = self.ctx
        before = ctx.container_items("host", SMALL_CHEST)
        check(ctx, "both games start with the same chest", dict(host=before, guest=ctx.container_items("guest", SMALL_CHEST)),
              chest.agreement, setup=True)
        ctx.console_on("host", f"{SMALL_CHEST:X}.additem {SWEETROLL:X} {sweet_rolls}")
        ctx.console_on("host", f"{SMALL_CHEST:X}.additem f {gold}")
        total = before.get(GOLD, 0) + gold
        # A chest's contents reach a guest while it views them (HostHolders::Refresh): its closed chest stays as it
        # was (20261220-053851, 054025, 054353). Its take-all and bag gains judge what the guest sees.
        until(ctx, "the host's chest holds the sweet rolls and gold", lambda: self._chest("host"),
              lambda row: inventory.counts(row, dict(rolls=sweet_rolls, gold=total)), 5, setup=True)
        return total

    def _chest(self, who):
        return dict(rolls=self.ctx.item_count(who, SMALL_CHEST, SWEETROLL), gold=self.ctx.item_count(who, SMALL_CHEST, GOLD))

    def guest_empties_chest(self):
        self.ctx.take_all("guest", SMALL_CHEST)
        expect_host_menu_closed(self.ctx, "ContainerMenu")

    def expect_chest_empty(self):
        ctx = self.ctx
        for who in travel.PLAYERS:
            until(ctx, f"[{who}] the chest has no sweet rolls or gold left", lambda: self._chest(who),
                  lambda row: inventory.counts(row, dict(rolls=0, gold=0)), 5)
        until(ctx, "both games agree on the emptied chest",
              lambda: {who: ctx.container_items(who, SMALL_CHEST) for who in travel.PLAYERS}, chest.agreement, 5)

    # Finn's Lute

    def reset_lute_quest(self):
        self.ctx.console_on("host", "resetquest BardsCollegeLute")
        self.ctx.client_quest_matches(LUTE_QUEST, "Finn's Lute reset")
        self.ctx.reset_quest_fragments()

    def guest_world_script_sets_stage(self, stage):
        world_script_sets_stage(self.ctx, "guest", LUTE_QUEST, stage)

    def fragment_runs(self):
        """Each journal with its fragment runs since reset_lute_quest (quest_fragments: the counter armed there)."""
        rows = journals(self.ctx, LUTE_QUEST)
        return {who: dict(row, fragments=self.ctx.quest_fragments(who, LUTE_QUEST)) for who, row in rows.items()}

    def expect_guest_world_script_ignored(self):
        until(self.ctx, "a guest's world script leaves both journals reset", self.fragment_runs,
              quests.guest_world_script_ignored, 5)

    def expect_host_ran_its_script_stage(self):
        until(self.ctx, "the host's world script sets stage 15 once in both journals", self.fragment_runs,
              quests.host_script_stage, 5)

    def host_world_script_sets_stage(self, stage):
        world_script_sets_stage(self.ctx, "host", LUTE_QUEST, stage)

    def host_sets_stage(self, stage):
        self.ctx.console_on("host", f"setstage BardsCollegeLute {stage}")

    def expect_stage_done(self, stage):
        until(self.ctx, f"[host] stage {stage} is done", lambda: self.ctx.quest_snapshot("host", LUTE_QUEST),
              lambda row: quests.done(row, stage, "host"), 5)
        self.journals = self.ctx.client_quest_matches(LUTE_QUEST, f"stage {stage} is done")

    def expect_objective_and_one_stage_script(self):
        """The guest's journal shows objective 20. Only the host ran the stages' scripts."""
        check(self.ctx, "objective 20 is shown and only the host ran fragments",
              dict(objective=self.journals["guest"]["objectives"].get(20, 0),
                   host=self.ctx.quest_fragments("host", LUTE_QUEST), guest=self.ctx.quest_fragments("guest", LUTE_QUEST)),
              quests.fragments)


class DungeonWolf:
    def __init__(self, ctx, npc, copy):
        self.ctx, self.npc, self.copy = ctx, npc, copy

    def carries(self, count):
        self.ctx.console_on("host", f"{self.npc:08X}.additem {SWEETROLL:X} {count}")
        # The host's wolf: a guest's copy is filled from it when the guest opens the body (HostHolders).
        wait_count(self.ctx, "the wolf carries the sweet rolls on the host", "host", self.npc, SWEETROLL, count, 10, setup=True)

    def killed_with_sword_by_host(self):
        self._fight("", "melee", self.npc, PLAYER, MELEE_GAP, lambda: self.ctx.give_sword(""))

    def killed_with_firebolt_by_guest(self):
        self._fight("client", "spell", self.copy, self.ctx.client_on_host(), SPELL_GAP,
                    lambda: self.ctx.give_spell("client", FIREBOLT))

    def _fight(self, attacker, weapon, target, killer, gap, arm):
        """Every blow is seen to land before the next one, until the wolf is dead on the host."""
        ctx = self.ctx
        self.attacker, self.weapon, self.killer = attacker, weapon, killer
        seen = actor_copy(ctx, "guest", self.copy) if attacker else ctx.host_world(self.npc).get("placement") or {}
        with GodMode(ctx):
            arm()
            place_before(ctx, attacker, target, gap, bearing=heading(seen))
            ctx.draw(attacker)
            strike_until_down(ctx, attacker, weapon, target, self.npc, killer)
            until(ctx, "the wolf dies on the host", lambda: (ctx.host_world(self.npc).get("state") or {}).get("dead"),
                  lambda dead: equals(dead, True, "wolf dead"), 8)

    def expect_kill_credited(self):
        recorded = until(self.ctx, "the host records a killer",
                         lambda: (self.ctx.host_world(self.npc).get("ai") or {}).get("killer"), travel.killer, 5)
        check(self.ctx, "the kill is the attacker's", recorded, lambda form: equals(form, self.killer, "killer"))

    def expect_same_body(self):
        """The copy dies too, and both bodies come to rest in one place."""
        ctx = self.ctx
        until(ctx, "the wolf's copy dies too", lambda: actor_copy(ctx, "guest", self.copy).get("dead"),
              lambda dead: equals(dead, True, "copy dead"), 5)
        rest = comes_to_rest(ctx, "the wolf's body comes to rest",
                             lambda: (ctx.host_world(self.npc).get("placement") or {}).get("position"), 0.5)
        until(ctx, "the copy's body lies with it", lambda: dict(owner=rest, copy=actor_copy(ctx, "guest", self.copy).get("actual")),
              lambda row: combat.together(row, POSITION_TOLERANCE), 5)

    def attacker_sheathes(self):
        attack_finished(self.ctx, self.attacker, self.weapon)
        self.ctx.sheathe(self.attacker)

    def looted_by_guest(self):
        self.ctx.take_all("guest", self.copy)
        expect_host_menu_closed(self.ctx, "ContainerMenu")

    def expect_body_empty(self):
        for who, body in (("host", self.npc), ("guest", self.copy)):
            wait_count(self.ctx, f"[{who}] the wolf has no sweet rolls left", who, body, SWEETROLL, 0, 5)


def strike_until_down(ctx, attacker, weapon, target, npc, killer):
    if attacker == "client":
        for hit in range(1, 16):
            if strike_wolf(ctx, npc, target, killer, weapon, hit):
                break
        return

    def outcome():
        wolf = ctx.host_world(npc)
        dead = (wolf.get("state") or {}).get("dead")
        # GraphFixture reads the first actor's flag and requires two distinct loaded forms.
        paired = None if dead is True else reading(ctx, "", "kill_move_check", attacker=npc, victim=killer).get("in_kill_move")
        return dict(health=(wolf.get("values") or {}).get("health"), dead=dead, paired=paired)

    for hit in range(1, 16):
        before = npc_health(ctx, npc)
        ctx.attack(attacker)
        row = until(ctx, f"[host] melee hit {hit} lands or starts a kill move", outcome,
                    lambda state: combat.wolf_hit(state, before), 3)
        if row["dead"] or row["paired"]:
            break


def attack_finished(ctx, attacker, weapon):
    hand = RIGHT_HAND if weapon == "spell" else None

    def read():
        casters = ctx.local_player(attacker).get("caster_states") if hand is not None else None
        names = ["IsCastingRight"] if hand is not None else ["IsAttacking", "bIsSynced"]
        flags = reading(ctx, attacker, "graph_bool", actor=PLAYER, names=names)
        return dict(casters=casters, missing=flags.get("missing"), values=flags.get("values"))

    until(ctx, f"[{attacker or 'host'}] the last {weapon} attack finishes", read,
          lambda row: travel.action_finished(row, hand), 5)
