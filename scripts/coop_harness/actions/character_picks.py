"""The characters a friend can enter the host's world with, chosen in the join panel."""
from contextlib import ExitStack, contextmanager
from uuid import uuid4

from . import native_save
from .create_guest import expect_entered_as_made, joins_as_new_character
from .visits import poses_end_as_hosts
from ..checks import join
from ..common import NEW_CHARACTER_NAME
from ..evidence import check
from ..game import between_visits, player_loaded


@contextmanager
def guest_characters(ctx):
    with ExitStack() as files:
        yield GuestCharacters(ctx, files)


class GuestCharacters:
    def __init__(self, ctx, files):
        self.ctx, self.files = ctx, files
        self.first = ctx.player_record("client")["key"]
        self.shown = None

    def goes_to_main_menu(self):
        self.ctx.guest_leaves_to_main_menu()

    def picks_first_character(self):
        """The one the host's world keeps from the guest's earlier visit."""
        self._picks("kept", name=self.ctx.kept_records("")[self.first]["name"], key=self.first)

    def loads_own_save(self):
        """A save of the guest's own, whose character has never visited this host."""
        ctx = self.ctx
        source = native_save.save_path(ctx, "host", "Pick" + uuid4().hex[:16])
        own = native_save.save_path(ctx, "guest", "Save900_0BEEF001_0_4F776E_Tamriel_000001_20260101120000_1_1")
        native_save.checkpoint(ctx, self.files, source, own)
        name = ctx.player_record("")["name"]
        ctx.console_on("client", f"load {own.stem}")

        def ready():
            status = ctx.guest.read_status() or {}
            return player_loaded(status) and between_visits(status) and ctx.player_record("client")["name"] == name

        ctx.wait_for("[guest] its player loads the save of its own", ready, 120)

    def picks_loaded_character(self):
        self.kept_before = sorted(self.ctx.kept_records(""))
        self._picks("bring", name=self.ctx.player_record("client")["name"])

    def creates_character(self):
        self.made = joins_as_new_character(self.ctx)

    def _picks(self, kind, **character):
        rows = self.ctx.joins_picking(f"picks its {kind} character", kind, **character)
        index, = join.choices(dict(characters=rows), kind, character.get("name"), character.get("key"))
        self.shown = rows[index]

    def expect_enters_as_shown(self):
        check(self.ctx, "[guest] plays with the name and level the panel showed",
              dict(shown=self.shown, plays=self.ctx.player_record("client")), join.shown_character)

    def expect_first_character(self):
        self.ctx.expect_plays(key=self.first, name=self.shown["name"])

    def expect_second_character(self):
        key = self.ctx.player_record("client")["key"]
        check(self.ctx, "the loaded save's character gets an id of its own", key,
              lambda key: join.new_key(key, self.kept_before))
        self.ctx.expect_plays(key=key, name=self.shown["name"])

    def expect_created_character(self):
        expect_entered_as_made(self.ctx, self.made)
        self.ctx.expect_plays(key=self.ctx.player_record("client")["key"], name=NEW_CHARACTER_NAME)

    def expect_room_as_hosts(self):
        poses_end_as_hosts(self.ctx)
