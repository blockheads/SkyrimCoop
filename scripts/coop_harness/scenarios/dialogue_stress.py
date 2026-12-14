"""The guest interrupts Lucan twice during his long answer."""
# hand-written: the walker found and the duo measured each case first (re/systems/dialogue.md, "The speaker dies or fights")

from .dialogue import claw_conversation, claw_handed_in, found_line, wait_claw_options
from ..actions import dialogue as talk
from ..checks import dialogue as rules
from ..common import CLAW_TOPIC, GOLDEN_CLAW_QUEST, LUCAN, LUCAN_TROUBLE_TOPIC
from ..evidence import check, until


def lucan_claw_under_stress(ctx):
    with claw_conversation(ctx, stress=True) as copy:
        ctx.voice_log_mark()
        ctx.pick_with_keys("client", LUCAN_TROUBLE_TOPIC)
        until(ctx, "Lucan answers", lambda: ctx.dialogue(""),
              lambda r: [] if rules.field(r, "current_info") else ["no current INFO"], 10)
        for _ in range(2):
            ctx.leave_dialogue("client")
            talk.activate(ctx, "client", copy)
        options = wait_claw_options(ctx)
        ctx.name_handle("lucan", {"host": LUCAN, "guest": copy})
        check(ctx, "Lucan's copy starts every voice file exactly as often as the host",
              dict(host=dict(ctx.voice_starts("", LUCAN)), guest=dict(ctx.voice_starts("client", copy))),
              rules.voice_starts)
        ctx.pick_with_keys("client", CLAW_TOPIC, found_line(options))
        claw_handed_in(ctx)
        until(ctx, "both games move MS13 past stage 60",
              lambda: {who: ctx.quest_stage(who, GOLDEN_CLAW_QUEST) for who in ("host", "guest")}, rules.stages, 20)
