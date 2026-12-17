"""A save named without the modded flag, loaded in a modded game. A quicksave after it once crashed Skyrim."""
from contextlib import ExitStack, contextmanager

from . import native_save, solo_save
from .session import party_visit
from .visits import save_name, solo_from_menu
from ..checks import join
from ..checks.session import differences, field
from ..errors import Inconclusive, cleanup
from ..evidence import check, observing, sample, until
from ..game import main_menu_ready

CHARACTER, OTHER = "0BADF00D", "0C0FFEE0"  # two playthroughs of their own, apart from any real one
SHOW_ALL = "FFFFFFFF"


@contextmanager
def unflagged_host_save(ctx):
    """The party goes back to the host's own playthrough at the end."""
    with ExitStack() as files:
        host = HostPlaythrough(ctx, files)
        try:
            yield host
        finally:
            with cleanup(ctx):
                host.restore()


class HostPlaythrough:
    def __init__(self, ctx, files):
        self.ctx, self.files = ctx, files
        self.visit = party_visit(ctx)
        self.loaded = False
        with observing("original host playthrough"):
            self.original = ctx.current_character("")
        if not self.original["game_modded"]:
            raise Inconclusive("The unflagged-load regression requires a modded game")
        self.save = native_save.save_path(ctx, "host", save_name(901, CHARACTER, False))
        self.own = native_save.save_path(
            ctx, "host", save_name(902, self.original["character"], self.original["modded"]))
        before = self._verified()
        native_save.checkpoint(ctx, files, self.save, self.own)
        self._guest_verifies(before)

    def _verified(self):
        count = guest_join(self.ctx).get("ahead")
        if type(count) is not int or count < 0:
            raise Inconclusive(f"Guest has no verified save count: {count}")
        return count

    def _guest_verifies(self, before):
        label = "the guest verifies the host's new save"
        last = before

        def advanced():
            nonlocal last
            last = self._verified()
            return last > before

        try:
            self.ctx.wait_for(label, advanced, 60)
        finally:
            sample(self.ctx, label, dict(before=before, ahead=last),
                   [] if last > before else [f"expected more than {before} verified saves"])

    def loads_unflagged_save(self):
        self.loaded = True
        self.ctx.console_on("", f"load {self.save.stem}")
        self.visit = party_visit(self.ctx, self.visit)

    def restore(self):
        if not self.loaded:
            return
        ctx = self.ctx
        ctx.console_on("", f"load {self.own.stem}")
        party_visit(ctx, self.visit)
        check(ctx, "reload original playthrough", dict(original=self.original, now=ctx.current_character("")),
              join.original_playthrough)

    def expect_guest_came_along(self):
        """The guest loads the save it verified during play. No second transfer."""
        world = self.visit[0]
        check(self.ctx, f"guest loads the verified save for world {world}", guest_join(self.ctx).get("timings"),
              lambda row: join.verified_save(row, world))

    def expect_safe_character(self):
        """Check before F5. A mismatched nonzero pair can invalidate the catalogue pointer in Save_Impl."""
        with observing("host playthrough after the unflagged load"):
            row = self.ctx.current_character("")
        self.character = check(self.ctx, f"Unsafe save character after loading {self.save.name}", row,
                               lambda r: join.loaded_character(r, CHARACTER, modded=True))

    def quicksaves(self):
        self.quick = self.ctx.make_host_quicksave()

    def expect_quicksave_belongs_to_character(self):
        expect_quicksave(self.ctx, self.files, self.quick, self.character)

    def adds_second_playthrough(self):
        """The same quicksave under another character's name, as a second playthrough in the folder."""
        other = native_save.save_path(self.ctx, "host", save_name(900, OTHER, False))
        native_save.unused(self.ctx, other, setup=True)
        native_save.copy_pair(self.ctx, self.files, self.quick, other)

    def expect_load_menu_lists_both(self):
        """The loaded character's saves first, then both playthroughs and Show all saves."""
        ctx = self.ctx
        with observing("host catalogue scan"):
            characters = ctx.scan_saves("").get("characters")
        check(ctx, "host scan contains both playthroughs", characters,
              lambda seen: [f"missing {c}" for c in (CHARACTER, OTHER) if c not in seen])
        check(ctx, "Host Load needs active saves, both characters and Show all saves", ctx.journal_character_rows(""),
              lambda row: join.catalogue_problems(row, {CHARACTER, OTHER, SHOW_ALL}))


@contextmanager
def unflagged_guest_save(ctx):
    """The guest plays alone at first. It ends as the character the host keeps for it."""
    kept = ctx.player_record("guest")
    refuse_existing_playthrough(ctx)
    ctx.guest_leaves_to_main_menu()
    with ExitStack() as files:
        solo_from_menu(ctx, "guest", "coc QASmoke")
        guest = GuestPlaythrough(ctx, files, kept)
        try:
            yield guest
        finally:
            if guest.visiting:
                # Quitting during a visit would only bring the solo game back.
                with cleanup(ctx):
                    ctx.disconnect_client()
            with cleanup(ctx):
                if not main_menu_ready(ctx.guest.read_status(live=True) or {}):
                    ctx.quit_to_main_menu("guest")
                    ctx.wait_for("the guest returns to the main menu",
                                 lambda: main_menu_ready(ctx.guest.read_status(live=True) or {}), 60)
                ctx.joins_picking("returns as the original guest", "kept", key=kept["key"])


def refuse_existing_playthrough(ctx):
    """F5 can retire an earlier quicksave. Never borrow a playthrough or an orphan co-save."""
    for path in native_save.save_path(ctx, "guest", "probe").parent.iterdir():
        fields = path.stem.split("_")
        if len(fields) > 1 and fields[1].upper().zfill(8) == CHARACTER:
            raise ctx.failure(f"The guest already has files for character {CHARACTER}")


class GuestPlaythrough:
    def __init__(self, ctx, files, kept):
        self.ctx, self.files, self.kept = ctx, files, kept
        self.visiting = False

    def _items(self):
        return field(self.ctx.player_record("guest"), "items", dict)

    def earns_gold_alone(self):
        """A balance unlike the one the host keeps, so the two inventories cannot be confused."""
        before = self._items().get("0:F", 0)
        extra = 17 if before + 17 != self.kept["items"].get("0:F") else 18
        self.gold = {"0:F": before + extra}
        self.ctx.console_on("guest", f"player.additem f {extra}")
        until(self.ctx, "the solo inventory has distinct gold", self._items,
              lambda items: differences(items, self.gold), 15, setup=True)

    def saves_and_loads_unflagged(self):
        name = save_name(904, CHARACTER, False)
        solo_save.console_save(self.ctx, self.files, "guest", name)
        solo_from_menu(self.ctx, "guest", f"load {name}")

    def expect_solo_game_loaded(self):
        check(self.ctx, "unflagged solo load in a modded game", self.ctx.current_character("guest"),
              lambda row: join.loaded_character(row, CHARACTER, modded=True))  # 442580: the name's flag or the game's
        self.solo = check(self.ctx, "solo gold after loading", self._items(),
                          lambda items: differences(items, self.gold))

    def visits_host(self):
        self.visiting = True
        self.ctx.joins_picking("visits before saving again", "kept", key=self.kept["key"])

    def expect_kept_inventory(self):
        check(self.ctx, "kept guest has a different inventory", self._items(),
              lambda items: ["kept guest still has the solo inventory"] if items == self.solo else [])

    def leaves(self):
        self.ctx.disconnect_client()
        self.visiting = False
        until(self.ctx, "the restored solo game takes input", lambda: self.ctx.takes_input("guest"),
              lambda ready: [] if ready else ["no input after leaving"], 30)

    def expect_solo_game_back(self):
        check(self.ctx, "leaving restores the solo inventory", dict(items=self._items()),
              lambda row: differences(row, {"items": self.solo}))

    def expect_safe_character(self):
        self.character = check(self.ctx, "Unsafe save character after the guest's return",
                               self.ctx.current_character("guest"),
                               lambda row: join.loaded_character(row, CHARACTER, modded=True))

    def quicksaves(self):
        self.quick = self.ctx.make_quicksave("guest")

    def expect_quicksave_belongs_to_character(self):
        expect_quicksave(self.ctx, self.files, self.quick, self.character)

    def expect_load_menu_lists_it(self):
        check(self.ctx, "Guest Journal includes the restored playthrough", self.ctx.journal_character_rows("guest"),
              lambda row: join.catalogue_problems(row, {CHARACTER}))


def guest_join(ctx):
    with observing("guest save verification"):
        status = ctx.player_command("client", {"cmd": "status"})
        return field(field(status, "game", dict), "join", dict)


def expect_quicksave(ctx, files, quick, character):
    native_save.own_pair(ctx, files, quick)
    check(ctx, "quicksave names the loaded character", dict(stem=quick.stem, character=character),
          join.quicksave_problems)
