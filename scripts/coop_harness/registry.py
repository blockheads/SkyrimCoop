"""Canonical flow registration and fixture requirements, available without running games."""
from collections.abc import Mapping
from dataclasses import dataclass, field, replace
from typing import Callable


@dataclass(frozen=True)
class Round:
    """An additional mandatory round that needs its own launch."""
    name: str
    run: Callable
    fixture: str
    cell: str = ""
    save: str = ""
    example_args: str = ""


@dataclass(frozen=True)
class Flow:
    name: str
    tags: frozenset[str]
    fixture: str
    run: Callable
    doc: str
    cell: str = ""
    save: str = ""
    example_args: str = ""
    feature: str = ""
    requirements: tuple[str, ...] = ()
    tests: tuple[str, ...] = ()
    rounds: tuple[Round, ...] = ()

    def launch(self):
        if self.fixture == "loaded":
            return "duo --load-only --keep-running" + (f" --cell {self.cell}" if self.cell else "")
        if self.save:
            return f"duo --keep-running --save {self.save}"
        return "duo --keep-running"


@dataclass
class ScenarioPlan:
    selected: list[str] = field(default_factory=list)
    separate: list[Flow] = field(default_factory=list)
    excluded: dict[str, list[str]] = field(default_factory=dict)

    def consider(self, flow, tags, *, named, two_accounts):
        """Match the tags first, so a matching scene never disappears behind a fixture filter."""
        reason = ""
        if tags and tags.isdisjoint(flow.tags):
            if not named:
                return
            reason = "outside the requested tags"
        elif named:
            self.selected.append(flow.name)
            return
        elif "two-accounts" in flow.tags and not two_accounts:
            reason = "requires COOP_CLIENT_USER or an explicit name"
        elif flow.fixture in ("loaded", "scene"):
            self.separate.append(flow)
            return
        elif "input" in flow.tags and "gate" not in flow.tags and not tags:
            reason = "requires a tag or an explicit name"
        elif "late-save" in flow.tags and "late-save" not in tags:
            reason = "requires --tag late-save or an explicit name"
        elif "heavy" in flow.tags and "heavy" not in tags:
            reason = "requires --tag heavy or an explicit name"
        elif tags and "restart" in flow.tags and tags.isdisjoint({"restart", "gate", "heavy", "journey"}):
            reason = "requires --tag restart, gate, heavy, journey or an explicit name"
        if reason:
            self.excluded.setdefault(reason, []).append(flow.name)
        else:
            self.selected.append(flow.name)


class Registry(Mapping):
    def __init__(self):
        self._flows = {}
        self.launches = {}

    def discover(self, module):
        feature = module.__name__.split(".")[-2]
        if feature == "recorded":
            # A recorder draft has no reviewed feature, checks or gate membership. Only an explicit replay sees it.
            self.add(module.NAME, module.TAGS, module.run, doc=module.__doc__, feature=feature,
                     save=getattr(module, "SAVE", ""))
            return
        self.add(module.NAME, module.TAGS, module.run, doc=module.__doc__, feature=feature,
                 fixture=module.FIXTURE, cell=getattr(module, "CELL", ""), save=getattr(module, "SAVE", ""),
                 requirements=module.REQUIREMENTS, tests=module.TESTS, rounds=getattr(module, "ROUNDS", ()))

    def add(self, name, tags, run, *, fixture=None, doc=None, cell="", save="", example_args="",
            feature="", requirements=(), tests=(), rounds=()):
        if name in self.launches:
            raise ValueError(f"duplicate flow: {name}")
        tags = frozenset(tags)
        fixture = fixture or ("scene" if "scene" in tags else "saved-story" if "late-save" in tags else "baseline")
        rounds = tuple(rounds)
        for start in (fixture, *(part.fixture for part in rounds)):
            if start not in ("baseline", "saved-story", "scene", "loaded"):
                raise ValueError(f"unknown fixture: {start}")
        flow = Flow(name, tags, fixture, run, doc or run.__doc__ or name, cell, save, example_args,
                    feature, tuple(requirements), tuple(tests), rounds)
        launches = {name: flow}
        for part in rounds:
            if part.name in self.launches or part.name in launches:
                raise ValueError(f"duplicate round: {part.name}")
            launches[part.name] = replace(flow, name=part.name, run=part.run, fixture=part.fixture,
                                          cell=part.cell, save=part.save, example_args=part.example_args,
                                          doc=part.run.__doc__ or part.name, rounds=())
        self.launches.update(launches)
        if feature != "recorded":
            self._flows[name] = flow

    def required_launches(self, flow):
        yield flow
        for part in flow.rounds:
            yield self.launches[part.name]

    def __getitem__(self, name):
        return self._flows[name]

    def __iter__(self):
        return iter(self._flows)

    def __len__(self):
        return len(self._flows)
