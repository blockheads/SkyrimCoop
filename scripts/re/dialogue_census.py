#!/usr/bin/env python3
"""Census of what dialogue conditions read: every CTDA on every dialogue line (INFO) and on the quests' dialogue
conditions in the base game and its DLC, by condition function, run-on and parameter kind.

For docs/design/dialogue-on-guests.md: which lines a guest's own game could judge. Overrides are resolved (the last
plugin's record wins). Function names and parameter types come from the fetched references (CommonLibSSE-NG's
FunctionID, PapyrusExtender's ConditionParser: scripts/re/fetch_references.sh).

The last section classes each menu line by what a guest's game would need to judge it as the host does (the classes
and their evidence: docs/design/dialogue-on-guests.md); a line's class is its worst condition's, its quest's dialogue
conditions included.

    scripts/re/dialogue_census.py <Data dir> [--json out.json] [plugin.esm ...]
"""
import collections
import json
import pathlib
import re
import struct
import sys
import zlib

ROOT = pathlib.Path(__file__).resolve().parents[2]
DEFAULT_PLUGINS = ['Skyrim.esm', 'Update.esm', 'Dawnguard.esm', 'HearthFires.esm', 'Dragonborn.esm']
CATEGORIES = {0: 'Topic', 1: 'Favor', 2: 'Scene', 3: 'Combat', 4: 'Favors', 5: 'Detection', 6: 'Service', 7: 'Misc'}
RUN_ON = {0: 'Subject', 1: 'Target', 2: 'Reference', 3: 'CombatTarget', 4: 'LinkedRef', 5: 'QuestAlias',
          6: 'PackageData', 7: 'EventData'}
PLAYER_REF = 0x14


def reference_tables(reference):
    """{id: name} and {name: (param1 type, param2 type)} from the fetched references."""
    names, types = {}, {}
    header = reference / 'CommonLibSSE-NG/include/RE/T/TESCondition.h'
    in_enum = False
    for line in header.read_text().splitlines():
        if 'enum class FunctionID' in line:
            in_enum = True
        elif in_enum and (match := re.match(r'\s*k(\w+)\s*=\s*(\d+)', line)):
            names[int(match.group(2))] = match.group(1)
        elif in_enum and line.strip().startswith('}'):
            break
    parser = reference / 'plugins/PapyrusExtenderSSE/src/Papyrus/Util/ConditionParser.cpp'
    cases = []
    for line in parser.read_text().splitlines():
        if match := re.match(r'\s*case FUNC_ID::k(\w+):', line):
            cases.append(match.group(1))
        elif match := re.match(r'\s*paramTypes = \{ (.+), (.+) \};', line):
            pair = tuple(None if 'nullopt' in part else part.split('::k')[1] for part in match.groups())
            for case in cases:
                types[case] = pair
            cases = []
    return names, types


def subrecords(data):
    i, big = 0, None
    while i + 6 <= len(data):
        kind, size = data[i:i + 4], struct.unpack_from('<H', data, i + 4)[0]
        i += 6
        if kind == b'XXXX':
            big = struct.unpack_from('<I', data, i)[0]
            i += size
            continue
        if big is not None:
            size, big = big, None
        yield kind, data[i:i + size]
        i += size


class Plugins:
    def __init__(self, data_dir, plugins):
        self.order = [p.lower() for p in plugins]
        self.buffers = []
        self.forms = {}       # form id -> (plugin index, offset): the winning record
        self.kinds = {}       # form id -> record signature
        self.info_topic = {}  # INFO form id -> its topic
        for index, plugin in enumerate(plugins):
            buf = open(f'{data_dir}/{plugin}', 'rb').read()
            self.buffers.append(buf)
            size = struct.unpack_from('<I', buf, 4)[0]
            masters = [d[:-1].decode().lower() for k, d in subrecords(buf[24:24 + size]) if k == b'MAST']
            remap = [self.order.index(m) for m in masters] + [index]
            self._scan(index, buf, 24 + size, len(buf), remap, 0)

    def _scan(self, index, buf, start, end, remap, topic):
        i = start
        while i < end:
            kind, size = buf[i:i + 4], struct.unpack_from('<I', buf, i + 4)[0]
            if kind == b'GRUP':
                label, group_type = struct.unpack_from('<II', buf, i + 8)
                child_topic = self._global(label, remap) if group_type == 7 else topic
                self._scan(index, buf, i + 24, i + size, remap, child_topic)
                i += size
                continue
            form = self._global(struct.unpack_from('<I', buf, i + 12)[0], remap)
            self.forms[form] = (index, i, remap)
            self.kinds[form] = kind.decode()
            if kind == b'INFO':
                self.info_topic[form] = topic
            i += 24 + size

    @staticmethod
    def _global(form, remap):
        top = form >> 24
        return (remap[top] if top < len(remap) else remap[-1]) << 24 | form & 0xFFFFFF

    def record(self, form):
        """The winning record's subrecords, its form ids still the plugin's own, and the remap for them."""
        index, offset, remap = self.forms[form]
        buf = self.buffers[index]
        size, flags = struct.unpack_from('<II', buf, offset + 4)
        data = buf[offset + 24:offset + 24 + size]
        if flags & 0x40000:
            data = zlib.decompress(data[4:])
        return list(subrecords(data)), remap

    def of_kind(self, kind):
        return [form for form, k in self.kinds.items() if k == kind]

    def edid(self, form):
        if form not in self.forms:
            return ''
        for kind, data in self.record(form)[0]:
            if kind == b'EDID':
                return data[:-1].decode(errors='replace')
        return ''

    def base_of(self, form):
        if self.kinds.get(form) not in ('REFR', 'ACHR'):
            return None
        subs, remap = self.record(form)
        for kind, data in subs:
            if kind == b'NAME':
                return self._global(struct.unpack('<I', data)[0], remap)
        return None


def conditions(subs, remap, stop=None):
    """Each CTDA of a record up to `stop`: a dict, form ids global."""
    out = []
    for kind, data in subs:
        if stop and kind == stop:
            break
        if kind != b'CTDA' or len(data) < 32:
            continue
        op, comparison, function, _, p1, p2, run_on, reference, p3 = struct.unpack_from('<B3xIHHIIIIi', data)
        out.append({'or': bool(op & 1), 'aliases': bool(op & 2), 'global': bool(op & 4), 'swap': bool(op & 0x10),
                    'op': op >> 5, 'value': comparison, 'function': function, 'p1': p1, 'p2': p2, 'run_on': run_on,
                    'reference': Plugins._global(reference, remap) if reference else 0, 'p3': p3, 'remap': remap})
    return out


FORM_TYPES = {'ObjectRef', 'Actor', 'InvObjectOrFormList', 'Quest', 'Faction', 'Cell', 'Class', 'Race', 'ActorBase',
              'Global', 'ObjectOrFormList', 'Region', 'Keyword', 'Perk', 'Spell', 'MagicEffect', 'Location',
              'Scene', 'Package', 'Weather', 'Worldspace', 'Furniture', 'FormList', 'Shout', 'WordOfPower',
              'EquipType', 'VoiceType', 'IdleForm', 'MagicItem', 'Owner', 'Topic', 'EncounterZone', 'RefType',
              'AssociationType', 'Outfit', 'Art', 'Form', 'Object', 'KnowableForm', 'LocationRefType', 'EnchantmentItem',
              'Projectile', 'Message', 'Container', 'Light'}


def parameter_kind(plugins, condition, slot, declared):
    """What a parameter is: 'PlayerRef', 'alias', a record signature for a form, or the declared type's name."""
    value = condition['p1'] if slot == 0 else condition['p2']
    if declared is None:
        return None
    if declared not in FORM_TYPES:
        return declared
    if condition['aliases'] and declared in ('ObjectRef', 'Actor', 'Location'):
        return 'alias'
    form = Plugins._global(value, condition['remap']) if value else 0
    if form == PLAYER_REF:
        return 'PlayerRef'
    if form == 0:
        return f'{declared}:none'
    return f"{declared}:{plugins.kinds.get(form, '?')}"


def run_on_kind(plugins, condition):
    kind = RUN_ON.get(condition['run_on'], str(condition['run_on']))
    if kind == 'Reference':
        if condition['reference'] == PLAYER_REF:
            return 'PlayerRef'
        return 'Reference:' + plugins.kinds.get(condition['reference'], '?')
    return kind


# What a guest's game lacks for a condition (docs/design/dialogue-on-guests.md, "Conditions"); none: it holds it.
SCRIPT_VARIABLES = {'GetVMQuestVariable', 'GetVMScriptVariable', 'GetQuestVariable'}
LOCATION_DATA = {'GetKeywordDataForLocation', 'GetKeywordDataForCurrentLocation', 'GetLocationCleared',
                 'GetRefTypeAliveCount', 'GetMapMarkerVisible'}
SPEAKER_FLAGS = {'GetPlayerTeammate', 'GetTalkedToPC', 'IsBribedbyPlayer', 'IsInFavorState', 'IsInFriendStateWithPlayer',
                 'GetAlarmed', 'IsScenePlaying', 'GetArrestingActor', 'GetShouldAttack', 'IsKiller', 'GetDetected',
                 'IsIntimidatedbyPlayer', 'IsTalking', 'GetTalkedToPCParam'}
SAME_ANYWHERE = {'GetIsID', 'GetIsVoiceType', 'GetIsSex', 'GetIsRace', 'HasKeyword', 'GetIsObjectType', 'IsInList',
                 'HasAssociationType', 'HasParentRelationship', 'GetIsReference', 'GetStage', 'GetStageDone',
                 'GetQuestRunning', 'GetQuestCompleted', 'GetGlobalValue', 'GetIsAliasRef', 'LocAliasIsLocation',
                 'LocAliasHasKeyword', 'LocationHasKeyword', 'GetCurrentTime'}


def missing_for(described):
    name, run_on = described[0], described[1]
    if name in SCRIPT_VARIABLES:
        return 'script variables'
    if name in LOCATION_DATA:
        return 'location data'
    if name == 'GetRelationshipRank':
        return 'relationship ranks'
    if name == 'GetInContainer':
        return 'party item holder'
    if name == 'GetRandomPercent':
        return 'own roll (host only)'
    if name == 'GetDeadCount':
        return 'far actors'
    if run_on in ('Target', 'PlayerRef') or name.startswith('GetPC'):
        return None  # about the picker's own player
    if name in SPEAKER_FLAGS:
        return 'speaker flags'
    if name in SAME_ANYWHERE or (run_on == 'Reference:REFR' and name in ('GetDisabled', 'GetLocked', 'GetDistance')):
        return None
    if run_on in ('QuestAlias', 'LinkedRef') or run_on.startswith('Reference'):
        return 'far actors'  # an actor's state, right only while its copy is loaded here
    return None


def main():
    args = sys.argv[1:]
    out_json = None
    if '--json' in args:
        at = args.index('--json')
        out_json = args[at + 1]
        del args[at:at + 2]
    if not args:
        sys.exit(__doc__)
    reference = ROOT / 'reference'
    names, types = reference_tables(reference)
    plugins = Plugins(args[0], args[1:] or DEFAULT_PLUGINS)

    topics = {}
    for form in plugins.of_kind('DIAL'):
        subs, remap = plugins.record(form)
        topic = {'category': '?', 'subtype': '', 'quest': 0, 'branch': 0, 'edid': ''}
        for kind, data in subs:
            if kind == b'DATA' and len(data) >= 4:
                topic['category'] = CATEGORIES.get(data[1], str(data[1]))
            elif kind == b'SNAM':
                topic['subtype'] = data.decode(errors='replace')
            elif kind == b'QNAM':
                topic['quest'] = Plugins._global(struct.unpack('<I', data)[0], remap)
            elif kind == b'BNAM':
                topic['branch'] = Plugins._global(struct.unpack('<I', data)[0], remap)
            elif kind == b'EDID':
                topic['edid'] = data[:-1].decode(errors='replace')
        topics[form] = topic

    quests = {}
    for form in plugins.of_kind('QUST'):
        subs, remap = plugins.record(form)
        quest = {'edid': '', 'flags': 0, 'conditions': conditions(subs, remap, stop=b'NEXT')}
        for kind, data in subs:
            if kind == b'EDID':
                quest['edid'] = data[:-1].decode(errors='replace')
            elif kind == b'DNAM' and len(data) >= 2:
                quest['flags'] = struct.unpack_from('<H', data)[0]
        quests[form] = quest

    lines = []
    for form in plugins.of_kind('INFO'):
        subs, remap = plugins.record(form)
        topic = topics.get(plugins.info_topic[form], {'category': '?', 'subtype': '', 'quest': 0, 'edid': ''})
        line = {'form': form, 'topic': plugins.info_topic[form], 'category': topic['category'],
                'subtype': topic['subtype'], 'quest': topic['quest'], 'flags': 0, 'reset': 0, 'script': False,
                'conditions': conditions(subs, remap)}
        for kind, data in subs:
            if kind == b'ENAM' and len(data) >= 4:
                line['flags'], line['reset'] = struct.unpack_from('<HH', data)
            elif kind == b'VMAD':
                line['script'] = True
        lines.append(line)

    def describe(condition):
        name = names.get(condition['function'], f"#{condition['function']}")
        declared = types.get(name, (None, None))
        return (name, run_on_kind(plugins, condition), parameter_kind(plugins, condition, 0, declared[0]),
                parameter_kind(plugins, condition, 1, declared[1]), 'global' if condition['global'] else 'value')

    by_category = collections.Counter(line['category'] for line in lines)
    print('lines by category:', dict(by_category))
    print('lines by category/subtype:')
    for (category, subtype), count in sorted(collections.Counter((l['category'], l['subtype']) for l in lines).items()):
        print(f'  {category:10s} {subtype:5s} {count}')

    for scope, chosen in (('menu (category Topic)', [l for l in lines if l['category'] == 'Topic']),
                          ('all', lines)):
        print(f'\n== {scope}: {len(chosen)} lines, {sum(len(l["conditions"]) for l in chosen)} conditions, '
              f'{sum(1 for l in chosen if not l["conditions"])} lines with none ==')
        items, touched = collections.Counter(), collections.Counter()
        detail, detail_lines = collections.Counter(), collections.Counter()
        for line in chosen:
            seen, seen_detail = set(), set()
            for condition in line['conditions']:
                described = describe(condition)
                items[described[0]] += 1
                detail[described] += 1
                seen.add(described[0])
                seen_detail.add(described)
            for name in seen:
                touched[name] += 1
            for described in seen_detail:
                detail_lines[described] += 1
        print('function: items, lines')
        for name, count in touched.most_common():
            print(f'  {name:36s} {items[name]:6d} {count:6d}')
        print('function / run on / param1 / param2 / compared: items, lines')
        for described, count in sorted(detail_lines.items(), key=lambda item: (-touched[item[0][0]], item[0][0], -item[1])):
            print(f'  {" | ".join(str(part) for part in described):90s} {detail[described]:6d} {count:6d}')

    print(f'\n== quests\' dialogue conditions: {len(quests)} quests, '
          f'{sum(1 for q in quests.values() if q["conditions"])} with some ==')
    quest_items = collections.Counter()
    for quest in quests.values():
        for condition in quest['conditions']:
            quest_items[describe(condition)] += 1
    for described, count in quest_items.most_common():
        print(f'  {" | ".join(str(part) for part in described):90s} {count:6d}')

    menu = [l for l in lines if l['category'] == 'Topic']
    needs, alone, examples, whole = collections.Counter(), collections.Counter(), collections.defaultdict(collections.Counter), 0
    for line in menu:
        both = line['conditions'] + quests.get(line['quest'], {'conditions': []})['conditions']
        missing = {missing_for(describe(c)) for c in both} - {None}
        if line['flags'] & 4 or line['reset']:
            missing.add('said-line history')
        whole += not missing
        for item in missing:
            needs[item] += 1
            alone[item] += len(missing) == 1
            examples[item][quests.get(line['quest'], {'edid': '?'})['edid']] += 1
    print(f'\n== menu lines a guest\'s game holds everything for: {whole} of {len(menu)} ==')
    for item, count in needs.most_common():
        print(f'  {item:22s} {count:6d} lines ({alone[item]} need only this): '
              + ', '.join(f'{quest} {n}' for quest, n in examples[item].most_common(8)))

    if out_json:
        for line in lines:
            line['described'] = [describe(c) for c in line['conditions']]
            line['ors'] = [c['or'] for c in line['conditions']]
            line['raw'] = [(c['function'], c['p1'], c['p2'], c['run_on'], c['reference'], c['p3'], c['op'], c['value'],
                            c['global']) for c in line['conditions']]
            del line['conditions']
        for quest in quests.values():
            quest['described'] = [describe(c) for c in quest['conditions']]
            del quest['conditions']
        json.dump({'lines': lines, 'topics': topics, 'quests': quests}, open(out_json, 'w'))


if __name__ == '__main__':
    main()
