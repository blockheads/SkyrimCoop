"""Character transfer, local admissions and return to the original solo game."""
from . import Missing
from .session import differences, field


SHEET = dict(name=str, level=int, gold=int, worn=int, favorites=int, globals=int, race=int,
             base=str, skills=str, perks=list, spells=list)


def sheet(record):
    values = {key: field(record, key, kind) for key, kind in SHEET.items()}
    if not values["base"] or not values["skills"]:
        raise Missing("empty base or skill fingerprint")
    return values


def starting_grants(rows):
    for record in rows.values():
        sheet(record)
    return [f"[{who}] {p}" for who, record in rows.items() for p in grants(record)]


def grants(record):
    # DLC1Init in the fresh inn, Dawnguard.esm in slot 02.
    problems = []
    if [0x0200D83A, 1] not in field(record, "perks", list):
        problems.append("missing DLC1Init perk 0200D83A rank 1")
    if 0x02012CCC not in field(record, "spells", list):
        problems.append("missing DLC1Init ability 02012CCC")
    return problems


def character_problems(before, after, installed=None):
    expected = sheet(before)
    if installed is not None:
        expected["installed"] = installed
    problems = differences(after, expected)
    for when, record in (("before", before), ("after", after)):
        if field(record, "base_bytes", int) <= 0:
            problems.append(f"{when} base has no bytes")
    if before["globals"] != 3:
        problems.append(f"expected three globals before transfer, got {before['globals']}")
    return problems


def arrival_problems(row):
    return [f"[{who}] {p}" for who in ("host", "guest")
            for p in character_problems(row["before"][who], row["after"][who], installed=who == "guest")]


def changed_character(row, host, level, gold):
    sheet(row)
    problems = differences(row, dict(level=level, gold=gold))
    for key in ("base", "race", "perks", "spells", "skills"):
        if row[key] == host[key]:
            problems.append(f"{key} still matches the host")
    return problems


def joined_world(joined, host):
    port, world = field(host, "port", int), field(host, "world", int)
    problems = differences(joined, dict(port=port, world=world, transfer=True))
    if port <= 0 or world <= 0:
        problems.append(f"invalid host port {port} or world {world}")
    return problems


def creator_problems(row, name):
    menus = field(row, "blocking", list)
    if menus:
        return [f"still naming the character in {menus}"]
    record = field(row, "character", dict)
    return differences(record, dict(installed=False, name=name)) + grants(record)


def starter_problems(row, name, race):
    problems = []
    for stage in ("made", "joined"):
        record = row[stage]
        expected = dict(name=name, race=race, level=1, installed=stage == "joined",
                        worn=2, stacks=3 if field(record, "gold", int) else 2)
        problems += [f"{stage} {p}" for p in differences(record, expected) + grants(record)]
    skills = field(row["made"], "skills", str)
    if not skills or field(row["joined"], "skills", str) != skills:
        problems.append(f"skills changed during transfer from {skills!r} to {row['joined']['skills']!r}")
    return problems


def prompt_problems(row):
    problems = differences(row["join"], {"state": "receiving_world", "visible": True})
    prompt = row["prompt"]
    if not field(prompt, "shown", bool):
        problems.append("cancel prompt is hidden")
    elif "Waiting for the host's game to save. Press Esc to cancel." not in field(prompt, "text", str):
        problems.append(f"wrong wait prompt {prompt['text']!r}")
    return problems


def tab_problems(row):
    problems = prompt_problems(row)
    if "TweenMenu" in field(row, "menus", list):
        problems.append("Tab opened the character menu during the join")
    return problems + differences(row, {"talking": True})


def status_view(status):
    """Discard unrelated world, actor and profiling data before keeping a heartbeat."""
    if not isinstance(status, dict) or status.get("ok") is False:
        return None
    view = {key: status.get(key) for key in ("player_id", "menus")}
    for section, keys in (
            ("player", ("has_3d",)),
            ("session", ("request", "port", "state", "active", "world_ready", "world", "transfer", "error", "pending_deletions")),
            ("line", ("online", "sent", "received", "connections")),
            ("game", ("players", "join", "save_sync"))):
        source = status.get(section)
        if isinstance(source, dict):
            view[section] = {key: source[key] for key in keys if key in source}
        elif source is not None:
            view[section] = source
    return view


def ready_problems(status, guest):
    session, line = field(status, "session", dict), field(status, "line", dict)
    seat = field(status, "player_id", int)
    problems = differences(session, dict(state="ready", world_ready=True)) + differences(line, dict(online=True))
    if (guest and seat <= 1) or (not guest and seat != 1):
        problems.append(f"unexpected {'guest' if guest else 'host'} seat {seat}")
    player = status.get("player")
    if not isinstance(player, dict) or player.get("has_3d") is not True:
        problems.append("player has no loaded 3D")
    return problems


def playing_problems(status, admission, *, guest, seat=None, hud=False):
    expected = dict(request=field(admission, "request", str), port=field(admission, "port", int),
                    world=field(admission, "world", int))
    problems = ready_problems(status, guest)
    problems += differences(status["session"], dict(expected, transfer=guest))
    if not expected["request"] or expected["port"] <= 0 or expected["world"] <= 0:
        problems.append(f"invalid original admission {expected}")
    for key in ("sent", "received"):
        if field(status["line"], key, int) <= 0:
            problems.append(f"no traffic {key}")
    if seat is not None:
        problems += differences(status, {"player_id": seat})
    if hud and set(field(status, "menus", list)) != {"HUD Menu"}:
        problems.append(f"expected only HUD, got {status['menus']}")
    return problems


def departed_problems(status, admission, *, menu=False):
    session = field(status, "session", dict)
    problems = differences(session, dict(request=admission["request"], state="disconnected", world=0,
                                         transfer=False, world_ready=not menu))
    problems += differences(status, dict(player_id=0)) + differences(status.get("line"), dict(online=False))
    menus = set(field(status, "menus", list))
    if menu:
        if "Main Menu" not in menus or "Loading Menu" in menus or status.get("player") is not None:
            problems.append(f"expected the main menu without a player, saw {sorted(menus)}")
    else:
        if "HUD Menu" not in menus or menus - {"HUD Menu", "LoadWaitSpinner"}:
            problems.append(f"expected the solo HUD, saw {sorted(menus)}")
        if not isinstance(status.get("player"), dict) or status["player"].get("has_3d") is not True:
            problems.append("solo player has no loaded 3D")
    return problems


def ended_notice(panel):
    """The host's own leaving, not a lost connection, is what the guest is told."""
    return differences(panel, dict(state="ended", reason="host_left", visible=True,
                                   message="The host ended the session."))


def cancellation_problems(status, request):
    session = field(status, "session", dict)
    problems = differences(session, dict(request=request, state="failed", error="join cancelled or refused",
                                         world=0, transfer=False, active=False, world_ready=True))
    problems += differences(status, dict(player_id=0)) + differences(status.get("line"), {"online": False})
    problems += differences(field(status, "game", dict).get("join"), dict(visible=False))
    if "Loading Menu" in field(status, "menus", list) or "Main Menu" in status["menus"]:
        problems.append(f"expected the loaded solo game, got {status['menus']}")
    if not isinstance(status.get("player"), dict) or status["player"].get("has_3d") is not True:
        problems.append("missing solo player")
    return problems


def guest_matches(records, counts):
    rows = field(records, "characters", list)
    ids = [field(r, "id", int) for r in rows]
    player = field(records, "player", int)
    if len(set(ids)) != len(ids) or any(i <= 0 for i in ids) or player not in ids:
        return [], [f"invalid party ids {ids} for player {player}"]
    return [r["id"] for r in rows if r["id"] != player and not differences(r, counts)], []


def record_problems(row):
    matches, problems = guest_matches(row["records"], row["counts"])
    if len(matches) != 1 or (row.get("identity") is not None and matches != [row["identity"]]):
        problems.append(f"expected one guest {row.get('identity')} with {row['counts']}, found {matches}")
    return problems


def quit_problems(pair, previous=None):
    problems = []
    for who, guest in (("host", False), ("guest", True)):
        status = field(pair, who, dict)
        original = (previous or pair)[who]
        game = field(status, "game", dict)
        issues = playing_problems(status, field(original, "session", dict), guest=guest,
                                  seat=field(original, "player_id", int))
        issues += differences(status["session"], dict(active=True))
        issues += differences(game.get("join"), {"state": "joined" if guest else "hosting"})
        players = field(game, "players", list)
        if len(players) != 1 or field(players[0], "host", bool) is not guest:
            issues.append(f"expected the other player in the roster, saw {players}")
        elif not field(players[0], "name", str).strip():
            issues.append("other player has no name")
        if status["player_id"] != (2 if guest else 1):
            issues.append(f"unexpected fresh seat {status['player_id']}")
        problems += [f"[{who}] {p}" for p in issues]
    host = pair["host"]["session"]
    return problems + differences(pair["guest"]["session"], dict(port=host["port"], world=host["world"]))


def survivor_problems(status, admission, guest, *, dismissed=False):
    if guest:
        problems = departed_problems(status, admission)
    else:
        problems = playing_problems(status, admission, guest=False)
    problems += differences(status["session"], dict(active=not guest))
    problems += differences(status["line"], dict(connections=[]))
    game = field(status, "game", dict)
    problems += differences(game, dict(players=[]))
    if not guest or dismissed:
        problems += differences(game.get("join"), {"visible": False} if guest else {"state": "hosting"})
    return problems


def quit_copy(row, created):
    copies = field(row, "copies", list)
    if len(copies) != 1:
        return [f"expected one copy, saw {len(copies)}"]
    copy, = copies
    problems = differences(copy, dict(mode="copy", ready=True))
    if field(copy, "form", int) < created or not field(copy, "handle", int):
        problems.append(f"invalid copy binding {copy}")
    return problems


def player_problems(row):
    problems = []
    for who in ("host", "guest"):
        view = field(row, who, dict)
        copies = field(view, "copies", list)
        if len(copies) != 1:
            problems.append(f"[{who}] expected one copy of seat {view['seat']}, got {len(copies)}")
        else:
            copy, = copies
            # The native observation includes the comparisons only once it has seen the bound copy.
            expected = dict(mode="copy", model=True, dead=False, ready=True)
            expected.update(looks=True, outfit=True, hands=True, state=True, process=True)
            issues = differences(copy, expected)
            if "root" not in copy:
                raise Missing(f"[{who}] missing root observation")
            if copy["root"] is None or not field(copy, "registration", int) or field(copy, "graph_tick", int) <= 0:
                issues.append("expected root, registration and playback")
            problems += [f"[{who}] {p}" for p in issues]
        if view.get("chickens"):
            problems.append(f"[{who}] guest chicken still drawn {view['chickens']}")
    return problems


def inn_problems(row):
    problems = []
    for who in ("host", "guest"):
        locals_ = row[who]["innkeeper"]
        if len(locals_) != 1:
            problems.append(f"[{who}] saw {len(locals_)} innkeepers")
        else:
            problems += differences(locals_[0], dict(mode="local", model=True, dead=False), f"[{who}] ")
            if locals_[0].get("root") is None:
                problems.append(f"[{who}] Orgnar has no root")
        if row[who]["birds"]:
            problems.append(f"[{who}] already has a chicken")
    return problems


def bird_problems(row, created, original):
    problems = []
    if row["others"]:
        problems.append(f"non-local actors {row['others']}")
    if len(row["birds"]) != 1:
        return problems + [f"expected one chicken, saw {len(row['birds'])}"]
    bird, = row["birds"]
    problems += differences(bird, dict(mode="local", model=True, dead=False))
    if bird.get("root") is None or field(bird, "form", int) < created:
        problems.append("expected a rendered, created chicken")
    if original is not None:
        problems += differences(bird, dict(form=original))
    return problems
