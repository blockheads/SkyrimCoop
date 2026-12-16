"""What a player earns by talking is its own: Ungrien can be persuaded and Amren sells One-handed lessons."""
from contextlib import contextmanager

from . import dialogue as talk
from .inventory import open_menus, purses, wait_menu
from .talks import Speaker, speaker
from ..checks import dialogue as rules, inventory
from ..common import (AMREN, ONE_HANDED_SKILL, SPEECH_SKILL, TRAINING_MENU, TRAINING_TOPIC, UNGRIEN,
                      UNGRIEN_PERSUADE_TOPIC, UNGRIEN_TOPIC)
from ..errors import cleanup
from ..evidence import check, sample, until

SPEECH = {"host": 30, "guest": 45}
PERSUASIONS = "Persuasions"


class Persuaded(Speaker):
    def skills(self):
        return {who: dict(speech=self.ctx.skill(who, SPEECH_SKILL), persuasions=self.ctx.misc_stat(who, PERSUASIONS))
                for who in ("host", "guest")}

    def persuaded_by(self, picker):
        """Raise the subject, then persuade him to say more."""
        picker.picks(UNGRIEN_TOPIC)
        picker.picks(UNGRIEN_PERSUADE_TOPIC)

    def expect_only_picker_learns(self, picker, before):
        until(self.ctx, f"the {picker.who} gains Speech experience and one persuasion", self.skills,
              lambda now: rules.persuaded(now, before, picker.who), 30)
        hold(self.ctx, "the other player gains nothing", self.skills,
             lambda now: rules.persuaded(now, before, picker.who), frames=120)


class Trainer(Speaker):
    def progress(self):
        return dict(skill={who: self.ctx.skill(who, ONE_HANDED_SKILL) for who in ("host", "guest")},
                    gold=self.ctx.carried_gold())

    def guest_asks_for_training(self):
        self.expect_line_ends()
        self.guest.picks(TRAINING_TOPIC)
        self.wait_training(True, 30)

    def expect_host_stays_out(self):
        hold(self.ctx, "training opens for the guest alone", lambda: open_menus(self.ctx, "host"),
             lambda menus: inventory.menu_state(menus, TRAINING_MENU, False), frames=60)

    def guest_buys_lesson(self):
        self.guest.presses_activate()

    def expect_only_guest_trained(self, before):
        """One level up for the guest, at its own cost, which the host's record shows. Returns that progress."""
        return until(self.ctx, "the guest alone gains one level and pays for it", self.progress,
                     lambda now: rules.trained(now, before), 10)

    def expect_no_free_lesson(self, trained):
        check(self.ctx, "opening training again changes nothing", self.progress(),
              lambda now: rules.same_progress(now, trained))

    def guest_closes_training(self):
        self.guest.presses_tab()
        self.wait_training(False, 10)

    def expect_guest_can_choose(self):
        until(self.ctx, "the guest is back at Amren's list", lambda: self.ctx.dialogue("guest"),
              lambda state: rules.talking(state, self.copy) + rules.pick_ready(state), 15)

    def wait_training(self, opened, seconds):
        wait_menu(self.ctx, "guest", TRAINING_MENU, opened, seconds,
                  description=f"the guest's training menu {'opens' if opened else 'closes'}")


def hold(ctx, description, read, problems, *, frames):
    """The reading has to stay right for this many host frames. The first wrong one fails."""
    start = talk.frame(ctx, "host")

    def observe():
        row = dict(read=read(), frame=talk.frame(ctx, "host"))
        if found := problems(row["read"]):
            sample(ctx, description, row, found)
            raise ctx.failure(f"{description}: " + " | ".join(found))
        return row

    until(ctx, f"{description} for {frames} frames", observe,
          lambda row: rules.after_frames(row["frame"], start, frames), 10)


@contextmanager
def ungrien_to_persuade(ctx, picker):
    """A fresh Ungrien, the player who persuades him and the other one. Both have the Speech for it."""
    before = {who: (ctx.skill(who, SPEECH_SKILL)[0], ctx.misc_stat(who, PERSUASIONS)) for who in SPEECH}
    try:
        with speaker(ctx, UNGRIEN, Persuaded) as ungrien:
            for who, level in SPEECH.items():
                ctx.console_on(who, f"player.setav speechcraft {level}")
            copy = ctx.client_on_host()
            until(ctx, "the host judges the guest by its own Speech",
                  lambda: dict(copy=ctx.actor_value("host", copy, SPEECH_SKILL),
                               guest=ctx.skill("guest", SPEECH_SKILL)[0]),
                  lambda row: rules.expect("copy's Speech", row["copy"], row["guest"]), 10)
            host, guest = ungrien.host, ungrien.guest
            yield (ungrien, guest, host) if picker == "guest" else (ungrien, host, guest)
    finally:
        for who, (level, persuasions) in before.items():
            with cleanup(ctx):
                ctx.console_on(who, f"player.setav speechcraft {level:.0f}")
            with cleanup(ctx):
                ctx.set_misc_stat(who, PERSUASIONS, persuasions)


@contextmanager
def amren_the_trainer(ctx):
    """Amren, with money for a lesson in both purses. Skills, lessons and gold are put back."""
    golds = purses(ctx, setup=True)
    before = {who: (ctx.skill(who, ONE_HANDED_SKILL)[0], ctx.trainings(who)) for who in ("host", "guest")}
    try:
        with speaker(ctx, AMREN, Trainer) as amren:
            ctx.set_party_gold(golds[""] + 2000)
            try:
                yield amren
            finally:
                with cleanup(ctx):
                    if TRAINING_MENU in ctx.menus("guest", required=True):
                        amren.guest_closes_training()
    finally:
        with cleanup(ctx):
            ctx.set_golds(golds, wait=False)
        for who, (level, lessons) in before.items():
            with cleanup(ctx):
                if ctx.skill(who, ONE_HANDED_SKILL)[0] != level:
                    ctx.console_on(who, f"player.setav onehanded {level:.0f}")
                ctx.trainings(who, lessons)
