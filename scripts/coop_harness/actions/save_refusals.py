"""Only the host saves and loads. Every way a guest tries is refused in its own chat and writes nothing."""
from contextlib import ExitStack, contextmanager
from uuid import uuid4

from . import native_save, solo_save
from .visits import guest_chat
from ..checks import join, session
from ..checks.inventory import lines_since
from ..checks.session import differences
from ..common import (
    HOME_CELL, INN, INN_DOOR_INSIDE, INN_DOOR_OUTSIDE, LOAD_REFUSAL, QUICKLOAD_KEY, QUICKSAVE_KEY, SAVE_REFUSAL,
)
from ..errors import Inconclusive, cleanup
from ..evidence import check, until


@contextmanager
def new_guest_visit(ctx):
    """A new visit makes the autosave's one notice due again. The guest has a real save and quicksave to load."""
    ctx.disconnect_client()
    ctx.rejoin_client()
    with loadable_saves(ctx) as name:
        try:
            yield RefusedGuest(ctx, name)
        finally:
            with cleanup(ctx):
                ctx.both_go(HOME_CELL)


@contextmanager
def loadable_saves(ctx):
    """Copies of the host's saves in the guest's folder. Only what this writes is removed."""
    def plant(source, load_name):
        target = ctx.save_file("client", load_name)
        native_save.unused(ctx, target, setup=True)
        native_save.copy_pair(ctx, files, source, target)

    with ExitStack() as files:
        checkpoint = ctx.journal_new_save("")
        if checkpoint is None:
            raise ctx.failure("The host Journal did not write a save")
        native_save.own_written_pair(ctx, files, checkpoint)
        name = "GuestLoadRefused_" + uuid4().hex[:16]
        plant(checkpoint, name)
        quick = ctx.make_host_quicksave()
        plant(quick, quick.stem)
        yield name


class RefusedGuest:
    def __init__(self, ctx, save):
        self.ctx, self.save = ctx, save
        self.visit = check(ctx, "guest installed before refusal", self._visit(), join.refusal_visit, setup=True)
        self.files = self._files()
        self.chat = guest_chat(ctx, "the start of the visit")
        self.host_chat = ctx.system_chat("")

    def _visit(self):
        status = self.ctx.guest.read_status(live=True)
        if not status:
            raise Inconclusive("No live guest status for refusal")
        admission = status.get("session", {})
        return dict(request=admission.get("request"), world=admission.get("world"), seat=status.get("player_id"),
                    online=status.get("line", {}).get("online"), transfer=admission.get("transfer"))

    def _files(self):
        folder = self.ctx.save_file("client", self.save).parent
        return {path.name: [path.stat().st_size, path.stat().st_mtime_ns]
                for pattern in ("*.ess", "*.skse") for path in folder.glob(pattern)}

    # What the guest tries

    def saves_in_console(self):
        self.ctx.console_on("client", "save SkyrimCoopGuestSave")

    def quicksaves(self):
        self.ctx.press_key("client", QUICKSAVE_KEY)

    def saves_in_journal(self):
        self.ctx.journal_new_save("client")

    def goes_to_inn(self):
        self.ctx.both_go(INN)

    def leaves_inn(self):
        self._takes_door(INN_DOOR_INSIDE)

    def enters_inn(self):
        self._takes_door(INN_DOOR_OUTSIDE)

    def _takes_door(self, door):
        ctx = self.ctx
        ctx.travel("client", lambda: ctx.activate_on("client", door), ctx.player_cell("client"))

    def loads_in_console(self):
        self.ctx.console_on("client", f"load {self.save}")

    def quickloads(self):
        self.ctx.press_key("client", QUICKLOAD_KEY)

    # What it is told

    def expect_save_refused(self, attempt):
        self._expect_told(attempt, SAVE_REFUSAL)

    def expect_no_second_notice(self, attempt):
        self._expect_told(attempt, SAVE_REFUSAL, times=0)

    def expect_load_refused(self, attempt):
        self._expect_told(attempt, LOAD_REFUSAL)
        self.expect_same_visit()

    def _expect_told(self, attempt, refusal, times=1):
        self.chat = guest_chat(self.ctx, attempt, self.chat, refusal, expected=times)
        seen = self.ctx.system_chat("")
        check(self.ctx, f"[host] sees nothing of the guest's {attempt}", dict(added=lines_since(self.host_chat, seen)),
              lambda row: join.private_notice(row, refusal))
        self.host_chat = seen

    def expect_empty_load_menu(self):
        ctx = self.ctx
        check(ctx, "guest Journal lists no saves or characters", ctx.journal_character_rows("client"),
              join.guest_listing)
        until(ctx, "closing the Load menu gives control back to the guest",
              lambda: dict(menus=sorted(ctx.menus("client")), input=ctx.takes_input("client")),
              session.overlay_problems, 10)

    def expect_same_visit(self):
        check(self.ctx, "the refusal leaves the guest in the same visit", self._visit(),
              lambda row: differences(row, self.visit))

    def expect_own_saves_untouched(self):
        check(self.ctx, "guest's save files", dict(before=self.files, after=self._files()), join.untouched_files)

    def expect_host_can_save(self):
        with ExitStack() as files:
            solo_save.console_save(self.ctx, files, "")
