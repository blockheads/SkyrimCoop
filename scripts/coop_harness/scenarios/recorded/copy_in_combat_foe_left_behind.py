"""A host's wolf fights the host's player, then the party goes into the inn and leaves it behind. The host's player
stays in combat a while (its own group still targets the wolf, 41238), and its copy on the guest must too: it was out
of combat (regen 5.0 against 1.75) in copy-leaves-water-with-owner and dive-client-player, where the river's wildlife
fought the host. The party travel's MoveTo resets the copy's AI (37313), stopping its fight in a later task, and its
group is made again with no target here (46899, 46874: 46873 needs one) (combat-targets.md, "Foes left behind, and a
warp")."""
# hand-written: the skyrim-coop MCP server failed to connect in this session; the steps are copy-regen-rate-in-combat's
# recorded staging and its expects, then a party travel
NAME = 'copy-in-combat-foe-left-behind'
TAGS = ['combat', 'copies']
DOC = "A host's wolf fights the host's player, then the party goes into the inn and leaves it behind: the host's player stays in combat a while (its own group still targets the wolf, 41238), and its copy on the guest stays in combat with it, holding a group with no target here (46873 needs one)."

INN = "RiverwoodSleepingGiantInn"
HOME = "coc QASmoke"


def run(ctx):
    try:
        ctx.name_players()
        ctx.stage({'npcs': [{'name': 'wolf', 'base': '23ABE', 'frozen': False}], 'players': {'host': {'near': 'wolf', 'gap': 150}}})
        ctx.fight('', 'wolf', 1, False)
        ctx.expect('host_player', 'actor', field='ai_state.in_combat', value=True, seconds=3.0)
        ctx.both_go("the inn", f"coc {INN}")
        ctx.expect('host_player', 'actor', game='host', field='ai_state.in_combat', value=True, seconds=3.0)
        ctx.expect('host_player', 'stays', field='ai_state.in_combat', value=True, seconds=3.0)
    finally:
        for instance in ("", "client"):
            ctx.console_on(instance, "player.stopcombat")
        ctx.both_go("the blank cell", HOME)
        ctx.unstage()
