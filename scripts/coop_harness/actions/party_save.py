"""The host's save files, the party each one brings back and the guest it keeps."""
import re
from contextlib import ExitStack, contextmanager
from dataclasses import dataclass
from pathlib import Path

from ..checks import saves, v1, visits
from ..checks.saves import PLAYERS
from ..checks.session import differences, field
from ..common import INN, INN_DOOR_INSIDE, QUICKLOAD_KEY, QUICKSAVE_KEY
from ..errors import Inconclusive
from ..evidence import check, until
from ..utilities import log
from . import arrival, join, native_save, population, solo_save, visit_exit
from ..save_files import save_entries, watch


@contextmanager
def party_saves(ctx):
    """Two fresh solo games in the inn, both save folders empty. Only the files saved here are removed."""
    with ExitStack() as files:
        yield PartySaves(ctx, files)


@dataclass(frozen=True)
class Saved:
    """One save with its co-save, and the characters it must bring back."""
    path: Path
    pair: dict
    records: dict
    files: ExitStack


class PartySaves:
    def __init__(self, ctx, files):
        self.ctx, self.files = ctx, files
        self.host_folder, self.guest_folder = empty_folders(ctx)
        self.owned = {}
        self.refused = dict(guest_saves=0, guest_loads=0)
        population.fresh(ctx, INN)
        refusals(ctx)

    def joins(self):
        ctx = self.ctx
        entered = arrival.run(ctx)
        self.original = entered["guest"]
        self.world = native_save.wait_world(ctx)
        ready(ctx)
        self.records = confirm(ctx, levels_and_gold(entered))
        if empty_folders(ctx, setup=False) != (self.host_folder, self.guest_folder):
            raise ctx.failure("Joining changed the save folders")

    def plays_on(self, gold):
        """The guest gains twice the host's gold, so every save holds its own two balances."""
        ready(self.ctx)
        self.records = advance(self.ctx, self.records, gold)
        self.expect_files()

    def expect_files(self):
        """The host's folder holds just this run's saves, unchanged. The guest's stays empty."""
        solo_save.check_folder(self.ctx, self.host_folder, self.owned)
        solo_save.check_folder(self.ctx, self.guest_folder, {})

    # Saves

    def _keep(self, path, kind, kept):
        files = self.files.enter_context(ExitStack())
        self.owned = own(self.ctx, files, self.host_folder, path, kind, kept)
        pair = {file: info for file, info in self.owned.items() if file not in kept}
        return Saved(path, pair, self.records, files)

    def saves_in_journal(self):
        return self._keep(self.ctx.journal_new_save(""), "Save", self.owned)

    def overwrites(self, saved):
        with watch(self.host_folder) as events:
            new = self._keep(solo_save.overwrite(self.ctx, saved.path, saved.pair), "Save", {})
        check(self.ctx, "Journal overwrite order", events,
              lambda row: saves.overwrite_order(row, {p.name for p in saved.pair}, {p.name for p in new.pair}))
        number = re.match(r"Save(\d+)", new.path.stem)
        if not number:
            raise Inconclusive(f"Cannot read save number from {new.path.name}")
        rows = self.ctx.journal_load_list("")["rows"]
        check(self.ctx, "Journal replacement", rows, lambda row: saves.replacement(row, int(number[1])))
        log(f"Journal overwrite {events}, Load rows {rows}")
        return new

    def quicksaves(self):
        self.ctx.tap_key("", QUICKSAVE_KEY)
        return self._keep(solo_save.rolling_save(self.ctx, self.host_folder, "Quicksave", 15, party=True),
                          "Quicksave", self.owned)

    def takes_inn_door(self):
        self.ctx.player_command("", {"cmd": "activate", "object": INN_DOOR_INSIDE})
        return self._keep(solo_save.rolling_save(self.ctx, self.host_folder, "Autosave", 45, party=True),
                          "Autosave", self.owned)

    def deletes(self, saved):
        saved.files.close()
        self.owned = {file: info for file, info in self.owned.items() if file not in saved.pair}
        self.expect_files()

    def expect_guest_receives_save(self):
        return self.ctx.guest_receives_save()

    @contextmanager
    def expect_no_world_update(self):
        """A save drains the frozen VM. That must not run the full co-op world update."""
        before = update_counters(self.ctx)
        yield
        check(self.ctx, "world updates during the save", dict(before=before, after=update_counters(self.ctx)),
              v1.updates)

    # Loads

    def quickloads(self):
        self.ctx.tap_key("", QUICKLOAD_KEY)

    def loads_from_journal(self, row=0):
        """Row 0 is the newest save."""
        self.ctx.load_latest_from_menu("", row=row)

    def expect_restored(self, saved):
        ctx = self.ctx
        self.world = native_save.wait_world(ctx, self.world)
        ready(ctx)
        self.records = confirm(ctx, saved.records)
        arrival.healthy(ctx)
        refusals(ctx, **self.refused)
        self.expect_files()
        log(f"{saved.path.name} restored both players in world {self.world}: {self.records}")

    def expect_outside_inn(self, expected=None):
        """An autosave filename alone can appear before the guest has followed the host. Returns where they are."""
        def places():
            return {who: self.ctx.game(who).rpc({"cmd": "actor_place", "actor": 0x14}) for who in PLAYERS}

        pair = until(self.ctx, f"both players arrive outside the inn at {expected or 'the same place'}", places,
                     lambda row: saves.exterior(row, expected), 45)
        return pair["host"]["worldspace"], pair["host"]["cell"]

    # Console saves, which the Journal does not list

    def players_move_apart(self):
        self.difficulty = native_save.native_difficulty(self.ctx, "host")
        native_save.require_difficulty(self.ctx, self.difficulty)
        self.positions = native_save.separate_players(self.ctx)

    def saves_and_loads_by_name(self, *, spawn):
        """Between the host's save and its load, the guest tries both and both players move on."""
        saved = levels_and_gold(self.records)
        self.world = native_save.round_trip(self.ctx, self.world, self.difficulty, saved, self.positions, first=spawn)
        for request in self.refused:
            self.refused[request] += 1
        refusals(self.ctx, **self.refused)
        self.expect_files()

    # What else a load brings back

    def readies_characters(self):
        """Noon, both players at rest and the host's magic unlike the guest's."""
        return join.prepare_party(self.ctx)

    def moves_past(self, characters):
        self.ctx.moves_past_save(characters["guest"]["saved"]["level"])

    def expect_characters(self, characters):
        join.expect_party_restored(self.ctx, characters, (self.world, 2))

    # The guest

    def guest_saves_in_journal(self):
        self.ctx.journal_new_save("guest", only_new=True)

    def guest_quicksaves(self):
        self.ctx.tap_key("guest", QUICKSAVE_KEY)

    @contextmanager
    def expect_guest_save_refused(self):
        ctx = self.ctx
        ready(ctx)
        self.expect_files()
        since = ctx.log_mark("guest")
        yield
        log(ctx.expect_logged("guest", "Save or load declined: Only the host saves", since))
        self.refused["guest_saves"] += 1
        refusals(ctx, **self.refused)
        ready(ctx)
        self.expect_files()

    def expect_still_together(self):
        native_save.same_world(self.ctx, self.world, "guest input leaves the party in its world")
        confirm(self.ctx, self.records)

    def guest_character(self):
        return native_save.read(self.ctx, "guest", "character")

    def guest_leaves(self):
        """The guest is back in its own game before the host stops, so neither exit hides the other."""
        ctx = self.ctx
        host, guest = (session(ctx, who) for who in PLAYERS)
        mark = ctx.log_mark("guest")
        visit_exit.leave(ctx, host_menu=False)
        visit_exit.wait_status(ctx, "guest", "back in the original solo game",
                               lambda s: visits.departed_problems(s, guest), 195, closed_since=mark)
        visit_exit.wait_status(ctx, "host", "hosting alone",
                               lambda s: visits.playing_problems(s, host, guest=False)
                               + differences(s.get("game"), {"players": []}))

    def expect_guest_home(self):
        visit_exit.same_character(self.ctx, "guest", self.original, installed=False)
        visit_exit.solo_records(self.ctx, "guest")

    def guest_rejoins(self, character):
        """Returns the characters the picker offered."""
        return self.ctx.joins_picking("returns from the solo overwrite", "kept", name=character["name"],
                                      key=self._guest_key())

    def expect_rejoined(self, character, offered):
        ctx = self.ctx
        choice = dict(choices=offered, key=self._guest_key(),
                      expected=dict(name=character["name"], level=character["level"]))
        check(ctx, "picker shows the retained guest", choice, saves.retained_guest)
        native_save.same_world(ctx, self.world, "rejoin preserves the host's world")
        ready(ctx)
        visit_exit.same_character(ctx, "guest", character, installed=True)
        confirm(ctx, self.records)
        arrival.healthy(ctx)
        refusals(ctx, **self.refused)
        self.expect_files()

    def _guest_key(self):
        return f"{self.records['guest']['id']:016x}"

    # The host alone

    def stops_hosting(self):
        """The host stays in its world, offline, once every queued deletion is done."""
        ctx = self.ctx
        host = session(ctx, "host")
        mark = ctx.log_mark("host")
        ctx.steam_command("host", "/leave")
        visit_exit.wait_status(ctx, "host", "offline with all queued deletions complete",
                               lambda s: visits.departed_problems(s, host)
                               + differences(s["session"], dict(active=False, pending_deletions=0)), closed_since=mark)
        ready(ctx)

    def host_earns(self, gold):
        """The archive keeps the last party. Only the host's own game counts solo progress."""
        ready(self.ctx)
        host = dict(self.records["host"], gold=self.records["host"]["gold"] + gold)
        self.ctx.console_on("host", f"player.additem f {gold}")
        native_save.expect_counts(self.ctx, {"host": {"gold": host["gold"]}})
        self.records = dict(self.records, host=host)
        self.expect_files()

    def expect_solo_restored(self, saved):
        ctx = self.ctx
        solo_save.expect_load(ctx, f"solo load from {saved.path.name}", saved.records["host"]["gold"])
        solo_save.refusals(ctx)
        self.records = saved.records
        native_save.expect_counts(ctx, {"host": {"id": self.records["host"]["id"]}, "guest": self.records["guest"]},
                                  archive=True)
        self.expect_files()

    def hosts_again(self):
        ctx = self.ctx
        previous, hosting = self.world, ctx.start_session("", _game=ctx.host)
        check(ctx, f"new host world after {previous}", hosting,
              lambda row: [] if field(row, "world", int) > 0 and row["world"] != previous
              else [f"world {row['world']}"])
        self.world = hosting["world"]

    def expect_guest_kept(self):
        """The host's own record of the guest. A portable guest file could hide its loss after a rejoin."""
        native_save.expect_counts(self.ctx, self.records, archive=True)
        self.expect_files()


def empty_folders(ctx, *, setup=True):
    host, guest = (native_save.save_path(ctx, who, "probe").parent for who in PLAYERS)
    if host.samefile(guest):
        raise Inconclusive("party-save needs separate host and guest save folders")
    for folder in (host, guest):
        solo_save.check_folder(ctx, folder, {}, setup=setup)
    return host, guest


def own(ctx, files, folder, path, kind, kept):
    if not path or path.parent != folder or not path.match(f"{kind}*.ess") or path in kept:
        raise ctx.failure(f"Expected a new {kind} in {folder}, got {path}")
    # Never adopt one of several candidates, even for a quicksave or autosave.
    if save_entries(folder) - set(kept) - {path, path.with_suffix(".skse")}:
        raise ctx.failure(f"Unexpected files alongside {path}")
    owned = kept | native_save.own_pair(ctx, files, path)
    solo_save.check_folder(ctx, folder, owned)
    return owned


def refusals(ctx, guest_saves=0, guest_loads=0):
    check(ctx, f"only {guest_saves} guest saves and {guest_loads} guest loads refused since startup",
          native_save.refusal_counts(ctx), lambda row: saves.party_refusals(row, guest_saves, guest_loads))


def ready(ctx):
    until(ctx, "both players regain input after the fade",
          lambda: dict(host=solo_save.controls(ctx, ""), guest=solo_save.controls(ctx, "guest")),
          lambda pair: [f"[{who}] {p}" for who, row in pair.items() for p in saves.ready(row)], 45)


def session(ctx, who):
    return native_save.read(ctx, who, "status").get("session")


def update_counters(ctx):
    updates = native_save.read(ctx, "host", "memory_sites").get("updates")
    if not isinstance(updates, dict):
        raise Inconclusive(f"unreadable host update counters {updates!r}")
    return updates


def levels_and_gold(players):
    return {who: {key: row[key] for key in ("level", "gold")} for who, row in players.items()}


def confirm(ctx, players):
    """The archive must agree on every given key, the native players on level and gold."""
    return native_save.confirm_counts(ctx, levels_and_gold(players), players)


def advance(ctx, records, amount):
    changed = {}
    for who, extra in (("host", amount), ("guest", 2 * amount)):
        changed[who] = dict(records[who], gold=records[who]["gold"] + extra)
        ctx.console_on(who, f"player.additem f {extra}")
    return confirm(ctx, changed)
