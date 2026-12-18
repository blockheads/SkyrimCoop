"""A friend's first evening: a character made at the main menu, a first item, and a return as that character."""
import math
from contextlib import contextmanager

from .journeys import PLAYER, Bags, actor_copy, close_menu, expect_kept
from .join import face_view
from .physics import place_before, player_position
from .session import host_alone
from .visits import poses_end_as_hosts
from ..checks import Missing, join, travel
from ..checks.inventory import equals
from ..checks.session import differences
from ..common import ACTIVATE_KEY, ITEM_LISTS, KHAJIIT_RACE, NEW_CHARACTER_NAME, NPC_FACE, SMALL_CHEST, SWEETROLL
from ..errors import cleanup
from ..evidence import check, until
from .magic import status

PRISONER_CLOTHES = (0x3C9FE, 0x3CA00)
KHAJIIT_SPELLS = (0x12FCD, 0x12FCC, 0xAA01D, 0xAA01E)
BASE_SPELLS = KHAJIIT_SPELLS[:2]  # Flames and Healing, on the character's base; the other two are the race's
SPOT = 30  # two players on one spot, as they stand when they arrive together
SKILLS = range(6, 24)  # OneHanded to Enchanting
FACELESS_NPC = 0x829B3  # a fox: no face of its own, so it shares the engine's one block (369711)
POOLS = ("health", "magicka", "stamina", "max_health", "max_magicka", "max_stamina")


@contextmanager
def new_friend(ctx):
    """The guest plays a fresh character. Its game then restarts and returns as the original guest."""
    original = ctx.player_record("guest")["key"]
    load_order = ctx.load_order_file(_game=ctx.game("guest")).read_bytes()
    try:
        yield NewFriend(ctx)
    finally:
        close_menu(ctx, "ContainerMenu")
        with cleanup(ctx):
            if ctx.game_state("guest").get("online"):
                ctx.disconnect_client()
                host_alone(ctx, "[host] drops the guest before baseline restart", 15, hosting=False)
        with cleanup(ctx):
            ctx.restart_client(load_order, dropped=bool(ctx.game_state("host").get("players")))
            ctx.joins_picking("returns as the original guest", "kept", key=original)


class NewFriend:
    def __init__(self, ctx):
        self.ctx = ctx

    # Leaving and joining

    def quits_to_main_menu(self):
        self.left_at = player_position(self.ctx, "guest")
        self.ctx.quit_to_main_menu("guest")

    def expect_gone(self):
        """The guest's character leaves the host's game, which keeps hosting."""
        ctx = self.ctx
        host_alone(ctx, "[host] drops the leaving guest", 15, hosting=False)

        def remaining():
            actors = status(ctx, "host").get("actors")
            if not isinstance(actors, dict):
                raise Missing("host actor list unavailable")
            return dict(copy=ctx.other_player(actors))

        until(ctx, "the guest's character leaves the host's game", remaining,
              lambda row: [] if row["copy"] is None else [f"guest copy {row['copy']:X} remains"], 15)
        check(ctx, "the host keeps hosting and the guest goes offline",
              dict(hosting=ctx.game_state("host").get("hosting"), online=ctx.game_state("guest").get("online")),
              lambda row: differences(row, dict(hosting=True, online=False)))

    def joins_with_new_character(self):
        self.made, self.sections, self.tints = self.ctx.joins_creating("names a new character and joins")
        self._arrived()
        self.key = self.record["key"]

    def rejoins_as_kept_character(self):
        self.ctx.joins_picking("rejoins as the kept character", "kept", key=self.key)
        self._arrived()

    def _arrived(self):
        # The HUD shows both party rows for a moment after an arrival.
        self.ctx.check_arrival_panels()
        self.record = self.ctx.player_record("guest")
        self.copy = self.ctx.client_on_host()

    def host_moves_away(self):
        """The host waits far from where the guest quit, so arriving at either place can be told apart."""
        ctx = self.ctx
        spots = [ctx.stage_spot(), ctx.load_home("host")["position"]]
        away = max(spots, key=lambda spot: math.dist(spot, self.left_at))
        place_before(ctx, "host", SMALL_CHEST, None, position=away)
        check(ctx, "the host stands clear of the guest's departure point",
              dict(player=player_position(ctx, "host"), other=self.left_at), lambda row: travel.clear(row, 200), setup=True)

    # The character

    def expect_created_looks(self):
        """The face tints and every part of the body chosen in the creator."""
        check(self.ctx, "the guest has the chosen face tints", dict(made=self.tints, now=self.record.get("tints")),
              lambda row: join.tint_problems(row["made"], row["now"]))
        now = self._base_sections()
        check(self.ctx, "the guest has the created body",
              {f"{flag:#x}": dict(own=data, copy=now[flag]) for flag, data in self.sections.items()}, join.base_problems)

    def _base_sections(self):
        return {flag: self.ctx.form_save("guest", PLAYER, base=True, flags=flag).get("data") for flag in self.sections}

    def expect_same_character(self):
        """The guest is the character it made, and the host sees that person, body and face."""
        ctx = self.ctx
        check(ctx, "the guest plays the character it made", {name: self.record.get(name) for name in ("key", "name")},
              lambda row: differences(row, dict(key=self.key, name=NEW_CHARACTER_NAME)))
        identity = {name: self.made[name] for name in ("name", "race", "female", "weight")}
        check(ctx, "both games show the created identity",
              dict(guest=ctx.player_snapshot("guest").get("identity"), host=actor_copy(ctx, "host", self.copy).get("identity")),
              lambda pair: [p for who, seen in pair.items() for p in differences(seen, identity, f"{who} ")])
        until(ctx, "the host's copy has the guest's body",
              lambda: dict(guest=self._body("guest", PLAYER), copy=self._body("host", self.copy)), join.copy_body_problems, 15)
        until(ctx, "the host's copy wears the created face", lambda: face_view(ctx, self.copy), join.face_problems, 15)

    def _body(self, game, form):
        """What that game reads of the character: its face section, level, pools, skills and spells."""
        ctx = self.ctx
        actor = ctx.player_snapshot(game) if form == PLAYER else (status(ctx, game).get("world") or {}).get(str(form)) or {}
        values = actor.get("values") or {}
        facts = dict(face=ctx.form_save(game, form, base=True, flags=NPC_FACE).get("data"),
                     level=(actor.get("identity") or {}).get("level"))
        facts.update({name: values.get(name) for name in POOLS})
        facts.update({f"skill {index}": ctx.actor_value(game, form, index) for index in SKILLS})
        return facts | {f"spell {spell:X}": ctx.has_spell(game, form, spell) for spell in KHAJIIT_SPELLS}

    def expect_shared_face_untouched(self):
        """Building the players' copies wrote no face into the block every face-less NPC base shares."""
        ctx = self.ctx
        check(ctx, "a face-less NPC base keeps the shared unset face on both games",
              {who: ctx.player_command(who, {"cmd": "form", "form": FACELESS_NPC}).get("face_morphs") for who in ("host", "guest")},
              join.shared_face_problems)

    def expect_starting_kit(self):
        """One set of prisoner's clothes, worn on both screens, and the race's spells."""
        ctx = self.ctx
        check(ctx, "the guest carries one set of prisoner's clothes",
              {f"{item:X}": ctx.item_count("guest", PLAYER, item) for item in PRISONER_CLOTHES},
              lambda row: differences(row, dict.fromkeys(row, 1)))
        until(ctx, "both games show the guest in prisoner's clothes",
              lambda: dict(guest=ctx.player_snapshot("guest").get("equipment"),
                           host=actor_copy(ctx, "host", self.copy).get("equipped")),
              lambda row: travel.dressed(row, PRISONER_CLOTHES), 15)
        check(ctx, "the guest knows its race's spells",
              {f"{spell:X}": ctx.has_spell("guest", PLAYER, spell) for spell in KHAJIIT_SPELLS},
              lambda row: differences(row, dict.fromkeys(row, True)))
        expect_kept(ctx, self.key, name=NEW_CHARACTER_NAME, items=dict.fromkeys(PRISONER_CLOTHES, 1), spells=BASE_SPELLS,
                    race=KHAJIIT_RACE)

    def expect_on_hosts_spot(self):
        ctx = self.ctx
        check(ctx, "the guest is in the host's cell", {who: ctx.player_cell(who) for who in travel.PLAYERS},
              lambda row: equals(travel.cell(row["guest"]), travel.cell(row["host"]), "guest cell"))
        check(ctx, "the guest arrives on the host's spot",
              dict(position=ctx.my_position("guest"), target=ctx.my_position("host")), lambda row: travel.nearby(row, SPOT))

    def expect_world_matches(self):
        poses_end_as_hosts(self.ctx)

    # The sweet roll

    def stands_at_chest(self):
        place_before(self.ctx, "guest", SMALL_CHEST, 100)

    def takes_one_sweet_roll(self):
        """Select the entry in the open chest and press Take once."""
        self.ctx.select_entry("guest", "ContainerMenu", ITEM_LISTS + ".ItemsList", "Sweet Roll")
        self.ctx.tap_key("guest", ACTIVATE_KEY)

    def bags(self):
        return Bags(self.ctx, SWEETROLL)

    def expect_sweet_roll_kept(self):
        """The guest has its one roll and so does the character the host would hand back."""
        check(self.ctx, "the guest carries its sweet roll", self.ctx.item_count("guest", PLAYER, SWEETROLL),
              lambda count: equals(count, 1, "sweet rolls"))
        expect_kept(self.ctx, self.key, items={SWEETROLL: 1})
