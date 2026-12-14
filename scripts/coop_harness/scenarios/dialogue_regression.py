"""Player-input coverage for competing picks, late closes and same-topic mouse choices."""
import contextlib
import uuid
from concurrent.futures import ThreadPoolExecutor

from ..actions import dialogue as talk
from ..actions.dialogue import highlight as highlight
from ..actions.inventory import count_now, purses
from ..actions.physics import place_before
from ..checks import dialogue as rules, inventory
from ..common import (BRENUIN, CLAW_FOUND_LINES, CLAW_TOPIC, GIVE_COIN_TOPIC, GOLDEN_CLAW, LUCAN,
                      LUCAN_TROUBLE_TOPIC, NO_CLAW_LINE)
from ..errors import cleanup
from ..evidence import check, until
from . import dialogue_mouse as mouse, dialogue_repro as evidence, menus
from .dialogue import claw_handed_in, dispel_charity, empty_claws, expect_claw_lines, wait_claw_options
from .dialogue_witness import guest_id


def competing_picks(ctx, double_click=False):
    """Race the host's click against a guest double click, or leave the host idle."""
    with checkpoint(ctx):
        _competing_picks(ctx, double_click)


def _competing_picks(ctx, double_click):
    folder = evidence.evidence_folder("double-click" if double_click else "competing-picks")
    start_golds = purses(ctx, setup=True)
    purse = start_golds[""]
    try:
        ctx.set_party_gold(max(purse, 10))
        ctx.console_on("", "set gamehour to gamehour + 5")
        with speaker(ctx, BRENUIN, folder) as (npc, copy):
            talk.activate(ctx, "client", copy)
            talk.activate(ctx, "", npc)
            until(ctx, "both beggar lists take input", lambda: talk.pair(ctx), rules.both_ready, 30)
            ctx.wait_npc_quiet()  # The end of the greeting re-arms the 750 ms gate.
            options = talk.shared_options(ctx, "before competing input")["guest"]
            check(ctx, "Brenuin offers the requested choices", options,
                  lambda r: rules.request_options(r, GIVE_COIN_TOPIC, not double_click), setup=True)
            index = next(i for i, o in enumerate(options["options"]) if o["topic"] == GIVE_COIN_TOPIC)
            highlight(ctx, "client", index)
            until(ctx, "both players highlight the coin", lambda: ctx.dialogue(""),
                  lambda r: rules.expect("host highlight", rules.cursor(r), index), 5)
            balance = purses(ctx)
            before, requested = click_choices(ctx, options["options"], index, double_click)
            winner = wait_winner(ctx, before, requested, "the host says one of the requested lines for its picker")
            until(ctx, "both movies show the winning choice",
                  lambda: {who: clicked_text(ctx, who) for who in ("host", "guest")},
                  lambda rows: rules.rendered(rows, winner["text"]), 3)
            evidence.capture(ctx, folder, "winning", accepted=winner, requested=requested)
            recover(ctx, folder, winner, balance, before)
            ctx.leave_dialogue("client")
            ctx.leave_dialogue("")
            talk.regain_input(ctx, "the recovered conversation can end normally")
    finally:
        dispel_charity(ctx)
        with cleanup(ctx):
            ctx.set_golds(start_golds)


def current_turn(ctx, game):
    return check(ctx, "read the current conversation before clicking", ctx.dialogue(game).get("shared"),
                 rules.current_turn)


def click_choices(ctx, options, index, double_click):
    requested = {guest_id(ctx): options[index]}
    targets = {}
    if double_click:
        mouse.hover(ctx, "client", index, mouse.calibrate(ctx, "client"))
    else:
        other = next(i for i, o in enumerate(options) if o["topic"] != GIVE_COIN_TOPIC)
        requested[1] = options[other]
        for name, choice in [("", other), ("client", index)]:
            scale = mouse.calibrate(ctx, name)
            targets[name] = mouse.target(ctx, name, choice, scale)
    before = current_turn(ctx, "")
    if double_click:
        ctx.click("client")
        ctx.click("client")
    else:
        with ThreadPoolExecutor(max_workers=2) as pool:
            clicks = [pool.submit(mouse_racing_pick, ctx, name, targets[name]["point"], 2 if name else 1)
                      for name in ("", "client")]
            for result in clicks:
                result.result()
    return before, requested


def recover(ctx, folder, winner, balance, before):
    paid = {"client": balance["client"] - int(winner["topic"] == GIVE_COIN_TOPIC), "": balance[""]}
    purses(ctx, "the guest alone pays for exactly one accepted choice", paid)
    wait_restored(ctx, before, 1, "both lists recover exactly one answer later", 45)
    after = purses(ctx)
    evidence.capture(ctx, folder, "recovered", accepted=winner, gold_before=balance, gold_after=after)
    check(ctx, "the payment stayed unchanged during recovery", after, lambda r: inventory.counts(r, paid))
    check(ctx, "recovery preserves the payment and the single answer",
          dict(purses=ctx.carried_gold(), **talk.pair(ctx)),
          lambda row: rules.recovered(row, before, paid))


def same_topic_mouse(ctx):
    with checkpoint(ctx):
        _same_topic_mouse(ctx)


def _same_topic_mouse(ctx):
    folder = evidence.evidence_folder("same-topic-mouse")
    start_golds = purses(ctx, setup=True)
    empty_claws(ctx)
    try:
        with evidence.lucan(ctx, folder) as copy:
            ctx.console_on("client", f"player.additem {GOLDEN_CLAW:X} 1")
            expect_claw_lines(ctx, "guest")
            ctx.pick_with_keys("client", LUCAN_TROUBLE_TOPIC)
            wait_claw_options(ctx, both=True)
            until(ctx, "both claw lists take input", lambda: talk.pair(ctx), rules.both_ready, 30)
            state = talk.shared_options(ctx, "before same-topic mouse choices")["guest"]
            check(ctx, "both claw answers remain visible", state,
                  lambda r: rules.claw_offers(r, CLAW_TOPIC, CLAW_FOUND_LINES, NO_CLAW_LINE))
            options = state["options"]
            forbidden = next(i for i, o in enumerate(options) if o["topic"] == CLAW_TOPIC and o["info"] == NO_CLAW_LINE)
            owned = next(i for i, o in enumerate(options) if o["topic"] == CLAW_TOPIC and o["info"] in CLAW_FOUND_LINES)
            scale = mouse.calibrate(ctx, "client")
            before, visitor = forbidden_choice(ctx, folder, options[forbidden], forbidden, scale)

            for index in [*range(len(options)), forbidden]:
                mouse.hover(ctx, "client", index, scale, settle=False)
            mouse.hover(ctx, "client", owned, scale)
            wanted = options[owned]
            evidence.rendered_choice(ctx, wanted, "owned")
            ctx.click("client")
            winner = wait_winner(ctx, before, {visitor: wanted}, "the host says the highlighted INFO for the guest")
            evidence.capture(ctx, folder, "accepted", wanted=wanted, accepted=winner)
            claw_handed_in(ctx)
            until(ctx, "the claw answer finishes before teardown",
                  lambda: dict(host=ctx.voice("host", LUCAN), guest=ctx.voice("guest", copy)), rules.voices_ended, 90)
    finally:
        with cleanup(ctx):
            if count := count_now(ctx, "client", 0x14, GOLDEN_CLAW):
                ctx.console_on("client", f"player.removeitem {GOLDEN_CLAW:X} {count}")
        with cleanup(ctx):
            ctx.set_golds(start_golds)


def forbidden_choice(ctx, folder, option, index, scale):
    mouse.hover(ctx, "client", index, scale)
    evidence.rendered_choice(ctx, option, "forbidden")
    visitor = guest_id(ctx)
    before = current_turn(ctx, "client")
    # TextCopy changes on click even when the host refuses the private answer.
    check(ctx, "the forbidden answer is a fresh click", clicked_text(ctx, "client"),
          lambda text: ["already clicked"] if text == option["text"] else [], setup=True)
    ctx.click("client")
    until(ctx, "the movie registers the forbidden row", lambda: clicked_text(ctx, "client"),
          lambda text: rules.expect("clicked text", text, option["text"]), 3)
    wait_restored(ctx, before, 0, "refusing the private line restores the original lists", 10)
    check(ctx, "refusal leaves the guest's claw", ctx.item_count("client", 0x14, GOLDEN_CLAW),
          lambda count: rules.expect("guest claws", count, 1))
    evidence.capture(ctx, folder, "refused", requested=option)
    return before, visitor


def clicked_text(ctx, instance):
    path = "_root.DialogueMenu_mc.TopicListHolder.TextCopy_mc.textField.text"
    return ctx.menu_var(instance, "Dialogue Menu", path)


def winning_pick(host, before, requested):
    if not rules.winning(host, before, requested):
        turn = host["shared"]
        choice = requested[turn["target"]]
        return dict(player=turn["target"], topic=choice["topic"], info=choice["info"], text=turn["picked"])


def wait_winner(ctx, before, requested, description):
    def problems(row):
        return rules.winning(row["host"], row["before"], row["requested"])

    row = until(ctx, "the host resolves the requested choice",
                lambda: dict(host=ctx.dialogue(""), before=before, requested=requested),
                lambda r: [] if rules.overshot(r["host"], before, 1) else problems(r), 10)
    check(ctx, description, row, problems)
    return winning_pick(row["host"], before, requested)


def wait_restored(ctx, before, steps, description, seconds):
    def settled(rows):
        if any(rules.overshot(state, before, steps) for state in rows.values()):
            return []
        return rules.restored(rows, before, steps)

    rows = until(ctx, "both dialogue lists settle after the click", lambda: talk.pair(ctx), settled, seconds)
    check(ctx, description, rows, lambda r: rules.restored(r, before, steps))


def restored(ctx, before, steps):
    return not rules.restored(talk.pair(ctx), before, steps)


def mouse_racing_pick(ctx, instance, point, clicks=1):
    ctx.move_cursor(instance, point)
    ctx.held_a_frame(instance)
    for _ in range(clicks):
        ctx.click(instance)


def ready(ctx, instances=("", "client")):
    return not rules.both_ready({name: ctx.dialogue(name) for name in instances})


def close_menus(ctx):
    for name in ("client", ""):
        for menu in ("BarterMenu", "Training Menu"):
            with cleanup(ctx):
                menus.close(ctx, name, menu)
    ctx.close_dialogues()
    talk.regain_input(ctx, "both players regain gameplay input")


@contextlib.contextmanager
def checkpoint(ctx):
    name = "DialogueCheck" + uuid.uuid4().hex[:10]
    home = ctx.player_cell("")
    hour = ctx.calendar("").get("hour")
    check(ctx, "read the dialogue fixture time and cell", dict(hour=hour, cell=home), rules.checkpoint, setup=True)
    save = ctx.save_game("", name)
    try:
        until(ctx, "the dialogue fixture checkpoint is written", ctx.saves_written(save),
              lambda written: rules.expect("written", written, True), 15, setup=True)
        yield
        later = (hour + 5) % 24
        ctx.console_on("", f"set gamehour to {later}")
        until(ctx, "both games move beyond the saved fixture time",
              lambda: {who: ctx.calendar(who).get("hour") for who in ("host", "guest")},
              lambda r: rules.hours(r, later), 15)
        ctx.console_on("", f"load {name}")
        until(ctx, "both games restore the pre-dialogue world and input",
              lambda: {who: talk.input_state(ctx, who, world=True) for who in ("host", "guest")},
              lambda r: rules.restored_world(r, home, hour), 90)
    finally:
        for path in (save, save.with_suffix(".skse")):
            with cleanup(ctx):
                path.unlink(missing_ok=True)


@contextlib.contextmanager
def speaker(ctx, base, folder):
    npc, _, copy = ctx.spawn_host_npc(base, restrained=True)
    try:
        place_before(ctx, "", npc, 110, bearing=90)
        place_before(ctx, "client", copy, 110, bearing=270)
        yield npc, copy
    except BaseException:
        with cleanup(ctx):
            evidence.capture(ctx, folder, "failure")
        raise
    finally:
        with cleanup(ctx):
            close_menus(ctx)
        with cleanup(ctx):
            ctx.remove_host_npc(npc)
