"""Both players press Activate on one horse in the same frame: the host's ride reaches the host first and keeps it, the guest's is refused and its player stands, never crouched (off at once, or on and then off if its get-on had started); the games agree on the horse.

Recorded with the repro MCP (docs/design/repro-mcp.md)."""
# recorded: 20261117-084441-two-players-race-for-horse.jsonl, 16 calls (scripts/check_scenarios.py)
NAME = 'two-players-race-for-horse'
TAGS = ['movement', 'ownership', 'spawn']
DOC = "Both players press Activate on one horse in the same frame: the host's ride reaches the host first and keeps it, the guest's is refused and its player stands, never crouched (off at once, or on and then off if its get-on had started); the games agree on the horse."


def run(ctx):
    try:
        ctx.scene(save=None, at='coc Riverwood', pin=False)  # unpinned: with the clock stopped, Riverwood's mill and fish drift apart
        ctx.console_on('', 'player.placeatme 109E3D 1')
        ctx.find('Horse', 'horse')
        ctx.place_before(instance='', target='horse', gap=130, bearing=90)
        ctx.place_before(instance='client', target='horse', gap=130, bearing=270)
        # hand-written: a line as between two machines, so the host's ride reaches the host first and the guest's
        # is refused; on loopback either ride could win, or the guest board as a passenger
        ctx.line_delay(150)
        mark = ctx.log_mark('client')  # hand-written: the guest's Activate must reach its mount hook (37864)
        ctx.together([
            lambda: ctx.hold_key('', 'e', 0.1),
            lambda: ctx.hold_key('client', 'e', 0.1),
        ], sync='frame')
        # hand-written: the host seated first, by then the guest's refusal has come back (or its get-on never linked)
        ctx.wait_seated(instance='')
        ctx.wait_off(instance='client')
        ctx.expect_logged('client', r'Activated mount', mark)
        ctx.expect_stands('guest_player', '', seconds=10.0)  # hand-written: the loser on its feet on both games, the host still riding (its host copy settles: sunk 21 units at 3 s once)
        ctx.line_delay(0)  # hand-written: the race decided, the rest and the closing comparison on a clean line
        ctx.horse_owned_by(horse='horse', owner='host')
        ctx.get_off(instance='')
        ctx.expect('horse', 'agree', within=5.0, seconds=0.0)
    finally:
        ctx.line_delay(0)  # hand-written: off again on a failure (unstage does too)
        ctx.remove('horse')
        ctx.unstage()
