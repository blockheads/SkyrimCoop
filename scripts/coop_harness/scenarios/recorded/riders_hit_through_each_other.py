"""Two players on one horse and a frozen wolf just ahead of it: the host's swings from the saddle land on the wolf, not on the guest riding with it: no damage, no reaction on either game, and no kill move picks the guest at 3 health.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261128-011026-riders-hit-through-each-other.jsonl, 35 calls (scripts/check_scenarios.py)
# hand-written from the recording: its spell steps left out (no rider casts on a horse, measured), the wolf by its
# spawn's id, the checks and cleanup added
# hand-written: the no-reaction trace and the 3-health kill-move phase, from riders-pass-through-each-other (merged here)
import time

from ...common import KILL_MOVE_RANDOM
from ...errors import TestFailure
from ...objects import AnimTrace
from ...utilities import log

NAME = 'riders-hit-through-each-other'
TAGS = ['combat', 'mounts', 'scene']
DOC = "Two players on one horse and a frozen wolf just ahead of it: the host's swings from the saddle land on the wolf, not on the guest riding with it: no damage, no reaction on either game, and no kill move picks the guest at 3 health."

# The reactions a landed blow plays on its victim's graph.
REACTIONS = ('staggerStart', 'recoilStart', 'recoilLargeStart', 'StaggerPlayer')


def run(ctx):
    try:
        ctx.scene(save=None, at='cow Tamriel 0 -4', pin=False)
        ctx.console_on('', 'player.placeatme 109E3D 1')
        ctx.find('Horse', 'horse')
        ctx.use('', 'horse')
        ctx.wait_seated(instance='')
        ctx.place_before(instance='client', target='horse', gap=130, bearing=90)
        ctx.use('client', 'horse')
        ctx.passenger_seated(instance='client', horse='horse')
        wolf = ctx.spawn_beside_host(base='00023ABE')
        ctx.name_handle('wolf', {'host': wolf})
        # The guest's seated copy stands at the host's own x, y: the attack cone (IsInAttackCone 47297) takes its
        # direction from a zero vector, 180 degrees off the heading, so with the horse facing south it is the right
        # swing's best target (measured: 13.6 degrees), and a wolf 30 degrees off the swing loses to it before the fix.
        ctx.console_on('', f"{ctx.resolve('horse', ''):x}.setangle z 180")
        ctx.npc_beside_rider(instance='', npc='wolf', horse='horse', right=95, ahead=55)
        ctx.console_on('', f'{wolf:x}.modav health 2000')  # it outlives the swings
        ctx.equip_weapon('', 77495)
        ctx.draw(instance='')

        def guest_health():
            value = ctx.player_health('client')
            if value is None:
                raise TestFailure("[client] no health in the guest's player snapshot")
            return round(value, 1)

        def swings(count, step):
            """`count` host swings; the guest's health and graph hold through them and the last one's delivery."""
            full = guest_health()
            copy = ctx.player_copy('')
            with AnimTrace(ctx, step, {'client': {0x14: 'guest'}, '': {copy: 'guest copy'}}, video=False) as trace:
                for _ in range(count):
                    ctx.attack(instance='')
                ctx.wait_for("[host] the last swing is over", lambda: not ctx.graph_bools('', 'IsAttacking')['IsAttacking'], 3)
                ended = time.monotonic() + 3  # the guest's own player holds through the last blow's delivery
                while time.monotonic() < ended:
                    if guest_health() < full:  # regeneration may raise it
                        raise TestFailure(f"{step}: [client] took the host's swings from the same horse: health {full} -> {guest_health()}")
                    if ctx.graph_bools('', 'bIsSynced')['bIsSynced']:
                        raise TestFailure(f"{step}: [host] a kill move paired it with the guest riding with it")
                    time.sleep(0.1)
                trace.take()
                reacted = [f"[{e['game'] or 'host'}] {e['who']} {e['event']}" for e in trace.entries
                           if e['kind'] == 'graph' and e.get('event') in REACTIONS]
                if reacted:
                    raise TestFailure(f"{step}: the guest reacted to a blow that passed through: {', '.join(reacted)}")

        wolf_health = lambda: ctx.host_npc_state(wolf)['health']
        before = wolf_health()
        swings(4, 'riders-swing')
        # Each blow takes about 7 from the wolf: three of four swings at least.
        ctx.wait_for("[host] the wolf took the swings the guest's copy would have taken", lambda: before - wolf_health() >= 18, 3,
                     explain=lambda: f"wolf {before} -> {wolf_health()}")
        # Nearly dead (as kill-move-kills-guest stages it): no kill move picks the guest either.
        ctx.console_on('', 'set KillMoveRandom to 100')
        ctx.console_on('client', f"player.damageav health {guest_health() - 3:.6f}")
        ctx.wait_for("[client] the guest at 3 health", lambda: guest_health() <= 3.5, 5)
        swings(3, 'riders-kill-move')
        if ctx.is_dead(ctx.player_snapshot('client')):
            raise TestFailure("[client] the guest died riding with the host")
    finally:
        for instance in ('client', ''):
            try:
                if (ctx.player_snapshot(instance).get('placement') or {}).get('riding'):
                    ctx.get_off(instance=instance)
            except TestFailure as error:  # the run's own failure stays the one reported
                log(f"cleanup: [{instance or 'host'}] could not get off: {error}")
        ctx.console_on('', f'set KillMoveRandom to {KILL_MOVE_RANDOM}')
        ctx.console_on('client', 'player.restoreav health 10000')
        ctx.remove('wolf')
        ctx.remove('horse')
        ctx.unstage()
