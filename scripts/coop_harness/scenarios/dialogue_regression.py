"""Player-input coverage for competing picks, late closes and same-topic mouse choices."""
import contextlib
import uuid
from concurrent.futures import ThreadPoolExecutor

from ..actions.dialogue import takes_pick
from ..common import (BRENUIN, CLAW_FOUND_LINES, CLAW_TOPIC, DOWN_KEY,
                      GIFT_OF_CHARITY, GIVE_COIN_TOPIC, GOLDEN_CLAW, LUCAN, LUCAN_TROUBLE_TOPIC,
                      NO_CLAW_LINE, UP_KEY)
from . import dialogue_mouse as mouse, dialogue_repro as evidence, menus
from .dialogue import expect_claw_lines


def clicked_text(ctx, instance):
    path = '_root.DialogueMenu_mc.TopicListHolder.TextCopy_mc.textField.text'
    return ctx.player_command(instance, {'cmd': 'menu_var', 'menu': 'Dialogue Menu', 'path': path})['value']


def winning_pick(host, before, requested):
    """HostDialogue advances step once per successful Say. A cursor move or list rebuild cannot win."""
    turn = host['shared']
    choice = requested.get(turn['target'])
    text = turn['picked']
    # The shared list appends [name] to private rows. The spoken answer uses the line itself.
    if (choice and turn['id'] == before['id'] != 0 and turn['step'] == before['step'] + 1
            and host['current_info'] == choice['info'] and text
            and (choice['text'] == text or choice['text'].startswith(text + ' ['))):
        return dict(player=turn['target'], topic=choice['topic'], info=choice['info'], text=text)


def restored(ctx, before, steps):
    host, guest = ctx.dialogue(''), ctx.dialogue('client')
    for state in (host, guest):
        turn = state['shared']
        if (not state['menu'] or not takes_pick(state) or turn['id'] != before['id']
                or turn['step'] != before['step'] + steps or (not steps and turn['list'] != before['list'])):
            return False
    return bool(host['options']) and guest['options'] == host['options']


def mouse_racing_pick(ctx, instance, point, clicks=1):
    ctx.move_cursor(instance, point)
    ctx.held_a_frame(instance)
    for _ in range(clicks):
        ctx.click(instance)


def ready(ctx, instances=('', 'client')):
    return all(ctx.menu_takes_pick(name) for name in instances)


def highlight(ctx, instance, index):
    while (current := ctx.cursor_index(instance)) != index:
        ctx.tap_key(instance, DOWN_KEY if current < index else UP_KEY)
        ctx.wait_for('the selection moves', lambda: ctx.cursor_index(instance) != current, 5)


def close_menus(ctx):
    for name in ('client', ''):
        for menu in ('BarterMenu', 'Training Menu'):
            menus.close(ctx, name, menu)
    ctx.close_dialogues()
    ctx.wait_for('both players regain gameplay input', lambda: all(ctx.takes_input(name) for name in ('', 'client')), 10)


@contextlib.contextmanager
def checkpoint(ctx):
    name = 'DialogueCheck' + uuid.uuid4().hex[:10]
    home = ctx.player_cell('')
    hour = ctx.calendar('')['hour']
    save = ctx.save_game('', name)
    ctx.wait_for('the dialogue fixture checkpoint is written', ctx.saves_written(save), 15)
    completed = False
    try:
        yield
        completed = True
    finally:
        if completed:
            later = (hour + 5) % 24
            ctx.console_on('', f'set gamehour to {later}')
            ctx.wait_for('both games move beyond the saved fixture time', lambda:
                         all(abs(ctx.calendar(n)['hour'] - later) < 0.1 for n in ('', 'client')), 15)
            ctx.console_on('', f'load {name}')
            ctx.wait_for('both games restore the pre-dialogue world and input', lambda:
                         all(ctx.player_cell(n) == home and ctx.takes_input(n) and ctx.game_state(n).get('online')
                             and abs(ctx.calendar(n)['hour'] - hour) < 0.1 for n in ('', 'client'))
                         and ctx.both_see_each_other(), 90)
        save.unlink(missing_ok=True)
        save.with_suffix('.skse').unlink(missing_ok=True)


@contextlib.contextmanager
def speaker(ctx, base, folder):
    npc, _, copy = ctx.spawn_host_npc(base, restrained=True)
    failed = False
    try:
        ctx.place_before('', npc, 110, 90)
        ctx.place_before('client', copy, 110, 270)
        yield npc, copy
    except BaseException:
        failed = True
        with contextlib.suppress(Exception):
            evidence.capture(ctx, folder, 'failure')
        raise
    finally:
        def cleanup():
            close_menus(ctx)
            ctx.remove_host_npc(npc)
        if failed:
            with contextlib.suppress(Exception):
                cleanup()
        else:
            cleanup()


def competing_picks(ctx, double_click=False):
    """double_click: only the guest picks, the coin by a real double click (the host's menu idle)."""
    with checkpoint(ctx):
        _competing_picks(ctx, double_click)


def _competing_picks(ctx, double_click):
    folder = evidence.evidence_folder('double-click' if double_click else 'competing-picks')
    purse = ctx.party_gold()
    start_golds = ctx.player_golds()
    try:
        ctx.set_party_gold(max(purse, 10))
        ctx.console_on('', 'set gamehour to gamehour + 5')
        with speaker(ctx, BRENUIN, folder) as (npc, copy):
            ctx.activate_on('client', copy)
            ctx.wait_for('the guest starts the beggar conversation', lambda: ctx.talking_to('client', copy), 10)
            ctx.activate_on('', npc)
            ctx.wait_for('the host joins the beggar conversation', lambda: ctx.talking_to('', npc), 10)
            ctx.wait_for('both beggar lists take input', lambda: ready(ctx), 30)
            # Past Brenuin's greeting: its end re-arms each menu's 750 ms gate, and a click then says nothing.
            ctx.wait_npc_quiet()
            ctx.client_shows_hosts_list('before competing input')
            options = ctx.dialogue('client')['options']
            index = next(i for i, option in enumerate(options) if option['topic'] == GIVE_COIN_TOPIC)
            highlight(ctx, 'client', index)
            ctx.wait_for('both players highlight the coin', lambda: ctx.cursor_index('') == index, 5)
            balance = ctx.player_golds()
            visitor = ctx.player_command('client', {'cmd': 'status'})['player_id']
            requested = {visitor: options[index]}
            targets = {}
            if double_click:
                mouse.hover(ctx, 'client', index, mouse.calibrate(ctx, 'client'))
            else:
                other = next(i for i, option in enumerate(options) if option['topic'] != GIVE_COIN_TOPIC)
                requested[1] = options[other]
                for name, choice in [('', other), ('client', index)]:
                    scale = mouse.calibrate(ctx, name)
                    targets[name] = mouse.target(ctx, name, choice, scale)
            before = ctx.dialogue('')['shared']
            if double_click:
                ctx.click('client')
                ctx.click('client')
            else:
                # The guest's racing pick is a real double click: still one accepted choice, one coin at most.
                with ThreadPoolExecutor(max_workers=2) as pool:
                    futures = [pool.submit(mouse_racing_pick, ctx, name, targets[name]['point'], 2 if name else 1) for name in ('', 'client')]
                    for future in futures:
                        future.result()
            winner = ctx.wait_for('the host says one of the requested lines for its picker',
                                  lambda: winning_pick(ctx.dialogue(''), before, requested), 10)
            ctx.wait_for('both movies show the winning choice', lambda: all(
                clicked_text(ctx, name) == winner['text'] for name in ('', 'client')), 3)
            evidence.capture(ctx, folder, 'winning', accepted=winner, requested=requested)
            cost = int(winner['topic'] == GIVE_COIN_TOPIC)
            # Only the guest picks the coin (the host the other line): it alone pays (inventory-changes.md, "Gold").
            paid = {'client': balance['client'] - cost, '': balance['']}
            ctx.wait_golds('the guest alone pays for exactly one accepted choice', paid)
            ctx.wait_for('both lists recover exactly one answer later', lambda: restored(ctx, before, 1), 45)
            after = ctx.player_golds()
            evidence.capture(ctx, folder, 'recovered', accepted=winner, gold_before=balance, gold_after=after)
            if after != paid or not restored(ctx, before, 1):
                raise ctx.failure(f'competing input changed the answer or the payment during recovery: {winner}, {after}')
            ctx.leave_dialogue('client')
            ctx.leave_dialogue('')
            ctx.wait_for('the recovered conversation can end normally', lambda: all(ctx.takes_input(n) for n in ('', 'client')), 10)
    finally:
        for name in ('', 'client'):
            ctx.console_on(name, f'player.dispel {GIFT_OF_CHARITY:X}')
        ctx.set_golds(start_golds)


def same_topic_mouse(ctx):
    with checkpoint(ctx):
        _same_topic_mouse(ctx)


def _same_topic_mouse(ctx):
    folder = evidence.evidence_folder('same-topic-mouse')
    start_golds = ctx.player_golds()
    if any(ctx.item_count(name, 0x14, GOLDEN_CLAW) for name in ('', 'client')):
        raise ctx.failure('the same-topic fixture needs both players to start without the golden claw')
    try:
        with evidence.lucan(ctx, folder):
            ctx.console_on('client', f'player.additem {GOLDEN_CLAW:X} 1')
            expect_claw_lines(ctx, 'guest')
            ctx.pick_with_keys('client', LUCAN_TROUBLE_TOPIC)
            ctx.wait_for('the two distinct claw lines are offered',
                         lambda: NO_CLAW_LINE in ctx.topic_infos('client', CLAW_TOPIC)
                         and bool(set(ctx.topic_infos('client', CLAW_TOPIC)) & CLAW_FOUND_LINES), 90)
            ctx.wait_for('both claw lists take input', lambda: ready(ctx), 30)
            ctx.client_shows_hosts_list('before same-topic mouse choices')
            options = ctx.dialogue('client')['options']
            forbidden = next(i for i, option in enumerate(options) if option['topic'] == CLAW_TOPIC and option['info'] == NO_CLAW_LINE)
            owned = next(i for i, option in enumerate(options) if option['topic'] == CLAW_TOPIC and option['info'] in CLAW_FOUND_LINES)
            scale = mouse.calibrate(ctx, 'client')
            mouse.hover(ctx, 'client', forbidden, scale)
            if mouse.value(ctx, 'client', 'selectedEntry.text') != options[forbidden]['text']:
                raise ctx.failure('the forbidden claw row renders the wrong text')
            visitor = ctx.player_command('client', {'cmd': 'status'})['player_id']
            before = ctx.dialogue('client')['shared']
            # onSelectionClick copies the actual row into TextCopy and hides the list. Only a restore can
            # show that same list again without advancing the turn (dialogue.md and rules/Menu.cpp).
            if clicked_text(ctx, 'client') == options[forbidden]['text']:
                raise ctx.failure('the forbidden row was already the last clicked line')
            ctx.click('client')
            ctx.wait_for('the movie registers the click on the forbidden row',
                         lambda: clicked_text(ctx, 'client') == options[forbidden]['text'], 3)
            ctx.wait_for('refusing the private line restores the original lists', lambda: restored(ctx, before, 0), 10)
            if ctx.item_count('client', 0x14, GOLDEN_CLAW) != 1:
                raise ctx.failure('the forbidden same-topic mouse choice took the claw')
            evidence.capture(ctx, folder, 'refused', requested=options[forbidden])
            # Un-settled hovers over every row first: the click still picks the last hovered row's INFO.
            for index in [*range(len(options)), forbidden]:
                mouse.hover(ctx, 'client', index, scale, settle=False)
            mouse.hover(ctx, 'client', owned, scale)
            if mouse.value(ctx, 'client', 'selectedEntry.text') != options[owned]['text']:
                raise ctx.failure('the owned claw row renders the wrong text')
            ctx.click('client')
            wanted = options[owned]
            winner = ctx.wait_for('the host says the highlighted INFO for the guest',
                                  lambda: winning_pick(ctx.dialogue(''), before, {visitor: wanted}), 10)
            evidence.capture(ctx, folder, 'accepted', wanted=wanted, accepted=winner)
            ctx.wait_for('the guest hands over the claw', lambda: ctx.item_count('client', 0x14, GOLDEN_CLAW) == 0, 20)
            if ctx.item_count('', 0x14, GOLDEN_CLAW):
                raise ctx.failure('the host was given the guest\'s claw')
            ctx.wait_for('the claw answer finishes before teardown',
                         lambda: ctx.line_over('', LUCAN) and ctx.line_over('client', LUCAN), 90)
    finally:
        count = ctx.item_count('client', 0x14, GOLDEN_CLAW)
        if count:
            ctx.console_on('client', f'player.removeitem {GOLDEN_CLAW:X} {count}')
        ctx.set_golds(start_golds)
