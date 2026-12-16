"""Hulda's two College lines, each said once, and the question only a guest who is no Nord can answer."""
from contextlib import contextmanager

from . import dialogue as talk
from .talks import Speaker, speaker
from ..checks import dialogue as rules
from ..common import (HULDA, HULDA_COLLEGE_LINES, HULDA_COLLEGE_TOPIC, NORD_RACE, ONMUND, ONMUND_GREETINGS,
                      ONMUND_NOT_A_NORD)
from ..errors import cleanup
from ..evidence import check, until


class Innkeeper(Speaker):
    def guest_asks_about_college(self):
        """Returns the line Hulda says."""
        self.guest.picks(HULDA_COLLEGE_TOPIC)
        return until(self.ctx, "Hulda says a College line", lambda: self.ctx.dialogue("host").get("current_info"),
                     lambda info: rules.one_of(info, HULDA_COLLEGE_LINES), 10)

    def expect_marked_said(self, info):
        until(self.ctx, "the host marks the line as said", lambda: self.ctx.info_said("host", info),
              lambda said: rules.expect("said", said, True), 10)

    def expect_same_words(self, info):
        check(self.ctx, "both games hear the same words",
              {who: self.ctx.player_command(who, {"cmd": "info_responses", "info": info}) for who in ("host", "guest")},
              rules.responses)

    def expect_other_college_line(self, said):
        for who in ("host", "guest"):
            talk.wait_list(self.ctx, who)
        check(self.ctx, "both lists offer the other College line", talk.pair(self.ctx),
              lambda rows: rules.unsaid(rows, HULDA_COLLEGE_TOPIC, HULDA_COLLEGE_LINES, said))


class Apprentice(Speaker):
    LONGEST_LINE = 60

    def expect_answer_named_for_guest(self):
        """Both menus list the answer only the guest can give, under the guest's name. Returns the line."""
        _, name = self.guest_player()
        lines = {talker.who: talker.expect_offered(ONMUND_NOT_A_NORD) for talker in (self.guest, self.host)}
        check(self.ctx, "both menus name the guest beside the answer", lines, lambda rows: rules.named_for(rows, name))
        return lines["guest"]["info"]

    def expect_still_talking(self):
        check(self.ctx, "Onmund goes on with the conversation", self.ctx.dialogue("host"),
              lambda state: rules.talking(state, self.npc))


@contextmanager
def unsaid_lines(ctx, infos):
    """Neither game has heard these lines, before and after."""
    forget(ctx, infos)
    try:
        yield
    finally:
        with cleanup(ctx):
            forget(ctx, infos)


def forget(ctx, infos):
    for who in ("host", "guest"):
        for info in infos:
            ctx.info_said(who, info, False)


@contextmanager
def hulda_on_the_college(ctx):
    with unsaid_lines(ctx, HULDA_COLLEGE_LINES), speaker(ctx, HULDA, Innkeeper) as hulda:
        yield hulda


@contextmanager
def onmund_and_a_breton_guest(ctx):
    """The host is a Nord and the guest a Breton until the end."""
    try:
        with unsaid_lines(ctx, ONMUND_GREETINGS), speaker(ctx, ONMUND, Apprentice) as onmund:
            ctx.console_on("guest", "player.setrace BretonRace")
            yield onmund
    finally:
        with cleanup(ctx):
            ctx.console_on("guest", "player.setrace NordRace")
            until(ctx, "the host sees the guest as a Nord again", lambda: ctx.player_race_on_host("guest"),
                  lambda race: rules.expect("race", race, NORD_RACE), 30)
