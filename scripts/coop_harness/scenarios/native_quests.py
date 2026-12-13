"""Read Skyrim's player journal, roles, stage dispatch and actual story-manager outcomes."""
from . import pickup, population
from ..common import BANNERED_MARE, CR03_QUEST, HOME_CELL, LUTE_QUEST


def read(ctx, quest=LUTE_QUEST, **options):
    return {who: ctx.player_command(who, {"cmd": "quest_status", "quest": quest, **options})
            for who in pickup.PLAYERS}


def wait_for(ctx, label, quest, check, timeout=15):
    last = {}

    def sample():
        for who in pickup.PLAYERS:
            state = ctx.game(who).read_status() or {}
            if not state.get("session", {}).get("world_ready"):
                return False
        last.update(read(ctx, quest))
        return check(last["host"], last["guest"])

    ctx.wait_for(label, sample, timeout, explain=lambda: f"last quest observations {last}")
    return last


def matches(host, guest):
    return all(host[field] == guest[field] for field in
               ("flags", "stage", "done", "objectives", "roles", "history"))


def at_stage(quest, stage):
    return quest["stage"] == stage and stage in quest["done"]


def run(ctx):
    population.fresh(ctx, HOME_CELL)
    # Set a stage before admission. A guest loading the save must not run its fragment or issue a live notice.
    read(ctx, arm=True)
    try:
        ctx.console_on("host", "resetquest BardsCollegeLute")
        ctx.console_on("host", "setstage BardsCollegeLute 15")
        before = wait_for(ctx, "host has stage 15 before admission", LUTE_QUEST,
                          lambda h, g: at_stage(h, 15) and g["stage"] != 15 and 15 not in g["done"] and h["stages"])
        pickup.connect(ctx)
        wait_for(ctx, "guest loads stage 15 quietly", LUTE_QUEST,
                 lambda h, g: h["snapshot_pages"] and at_stage(g, 15) and matches(h, g)
                 and not g["stages"] and not g["fragments"])
        host = ctx.player_command("host", {"cmd": "quest_status", "quest": LUTE_QUEST, "census": True})
        print(f"Journal with {host['journal_length']} entries sent {host['snapshot_bytes']} bytes "
              f"in {host['snapshot_pages']} pages with {host['snapshot_records']} quests "
              f"and {host['snapshot_history']} history entries. "
              f"{host['snapshot_role_records']} records carried roles, "
              f"{host['shared_running']} shared quests currently running")
        read(ctx, arm=True)
        ctx.console_on("guest", "setstage BardsCollegeLute 20")
        attempted = read(ctx)
        guest = attempted["guest"]
        if (not matches(attempted["host"], guest) or not at_stage(guest, 15)
                or guest["stages"] or guest["fragments"] or 20 in guest["done"]):
            raise ctx.failure(f"guest advanced a shared quest {attempted}")
        ctx.console_on("host", "setstage BardsCollegeLute 20")

        def displayed(host, guest):
            return (matches(host, guest) and at_stage(guest, 20) and [20, 1] in guest["objectives"]
                    and guest["listed"] and host["stages"] > 0
                    and guest["stages"] == guest["skipped"] == host["stages"]
                    and (host["fragments"] or before["host"]["fragments"]) and not guest["fragments"])

        wait_for(ctx, "both journals show the objective and only the host can run a fragment", LUTE_QUEST, displayed)
        ctx.console_on("host", "completequest BardsCollegeLute")
        wait_for(ctx, "the host completes Finn's Lute on both games", LUTE_QUEST,
                 lambda h, g: h["flags"] & 2 and matches(h, g) and not g["fragments"])
        ctx.console_on("host", "resetquest BardsCollegeLute")
        wait_for(ctx, "reset removes the completed state and stages", LUTE_QUEST,
                 lambda h, g: not h["flags"] & 2 and 20 not in h["done"] and matches(h, g))

        ctx.console_on("host", "stopquest CR03")
        wait_for(ctx, "CR03 stops", CR03_QUEST, lambda h, g: not h["flags"] & 0x81 and matches(h, g))
        read(ctx, CR03_QUEST, arm=True)
        ctx.console_on("host", "startquest CR03")
        roles = wait_for(ctx, "guest adopts the host's radiant picks", CR03_QUEST,
                         lambda h, g: h["flags"] & 1 and any(not r[1] and r[2] != 0x14 for r in h["roles"])
                         and matches(h, g) and not g["fragments"])
        guest = roles["guest"]
        print(f"CR03 guest saved roles {guest['native_roles']}, displayed {guest['roles']}, "
              f"marker reads {guest['marker_reads']}")
        ctx.console_on("host", "stopquest CR03")
        wait_for(ctx, "CR03 stops on both games", CR03_QUEST, lambda h, g: not h["flags"] & 0x81 and matches(h, g))
    finally:
        read(ctx, stop=True)


def single_arrival(host, guest, guest_id, origin):
    # CLOC names a location form. Each game has its own actor handles and event IDs.
    destination = guest["player_location"]
    if (not destination or destination == origin or host["player_location"] != destination
            or not host["player_handle"] or not guest["player_handle"]):
        return False
    own = [row for row in guest["arrivals"] if row["location"] == destination
           and row["handle"] == guest["player_handle"]]
    if not own or any(not row["done"] or row["visited"] or row["started"] for row in own):
        return False

    local = host["player_handle"]
    participants = {local, *host["copies"]}
    group = [row for row in host["arrivals"] if row["location"] == destination and row["handle"] in participants]
    handles = {row["handle"] for row in group}
    if local not in handles or len(handles) < 2 or not all(row["done"] for row in group):
        return False
    judged = [row for row in group if row["visited"]]
    return (len(judged) == 1 and judged[0]["started"] and sum(row["started"] for row in group) == 1
            and (judged[0]["handle"] == local or judged[0]["guest"] == guest_id))


def arrivals(ctx):
    population.fresh(ctx, HOME_CELL)
    pickup.connect(ctx)
    guest_id = ctx.player_command("guest", {"cmd": "status"})["player_id"]
    try:
        origin = read(ctx, arm=True)["guest"]["player_location"]
        ctx.console_on("guest", f"coc {BANNERED_MARE}")
        wait_for(ctx, "one party arrival starts quests on the host and none on the guest",
                 LUTE_QUEST, lambda h, g: single_arrival(h, g, guest_id, origin), timeout=75)
    finally:
        read(ctx, stop=True)
