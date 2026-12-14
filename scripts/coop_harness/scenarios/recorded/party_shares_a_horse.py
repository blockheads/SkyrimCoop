"""The party shares a horse: the host drives, the guest boards it with Activate and rides along seated on both games, the host drives them both, then gets off and the guest is off with it.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261117-175049-party-shares-a-horse.jsonl, 32 calls (scripts/check_scenarios.py)
from ...errors import cleanup
from ..mount_trace import stop_riders

NAME = 'party-shares-a-horse'
TAGS = ['mounts', 'movement', 'ownership', 'scene']
DOC = 'The party shares a horse: the host drives, the guest boards it with Activate and rides along seated on both games, the host drives them both, then gets off and the guest is off with it.'


def run(ctx):
    try:
        ctx.scene(save=None, at='cow Tamriel 0 -4', pin=False)
        ctx.console_on(instance='', command='player.placeatme 109E3D 1')
        ctx.find('Horse', 'horse')
        ctx.use('', 'horse')
        ctx.wait_seated(instance='')
        ctx.place_before(instance='client', target='horse', gap=130, bearing=90)  # beside it: head-on the crosshair takes the rider
        ctx.prompt_offers(instance='client', target='horse')  # hand-written: the ridden horse offers Ride (24716)
        ctx.watch_riders()  # hand-written: the playtest's T-pose as the guest got on; no get-on clip now (piece 5)
        ctx.use('client', 'horse')
        ctx.wait_seated(instance='client')
        ctx.passenger_seated(instance='client', horse='horse')
        # hand-written: seated at once (HorseEnterInstant, no paired clip): one pop to the saddle, 169 units, its riding
        # pose a frame later (73), measured; no get-on clip on any rider's graph (player-mount.md, "Sitting at once")
        ctx.riders_smooth(step='the guest gets on', snap=220.0, pop=0.05, forbid=('HorseEnter', 'pa_HorseEnter'))
        ctx.horse_owned_by(horse='horse', owner='host')
        ctx.drives(instance='', horse='horse')
        ctx.expect('horse', 'agree', within=5.0, seconds=3.0)
        ctx.riders_with_horse(horse='horse')  # hand-written: a seated copy's reference rides along (20318)
        ctx.passenger_seated(instance='client', horse='horse')
        ctx.watch_riders()  # hand-written: the playtest's warp as the host got off
        ctx.get_off(instance='')
        # hand-written: no pass-on since 2026-12-09 (docs/design/hold-parts.md): a passenger has no hold on the horse
        # and gets off with its driver, the horse the host's still
        ctx.wait_off(instance='client')
        ctx.horse_owned_by(horse='horse', owner='host')
        ctx.riders_smooth(step='the host gets off')
    finally:
        with cleanup(ctx):
            stop_riders(ctx)
        with cleanup(ctx):
            ctx.remove('horse')
        with cleanup(ctx):
            ctx.unstage()
