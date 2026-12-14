"""Canonical flow registration and fixture requirements, available without running games."""
from collections.abc import Mapping
from dataclasses import dataclass, field
from typing import Callable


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
        elif "input" in flow.tags and not tags:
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

    def add(self, name, tags, run, *, fixture=None, doc=None, cell="", save="", example_args=""):
        if name in self._flows:
            raise ValueError(f"duplicate flow: {name}")
        tags = frozenset(tags)
        fixture = fixture or ("scene" if "scene" in tags else "saved-story" if "late-save" in tags else "baseline")
        if fixture not in ("baseline", "saved-story", "scene", "loaded"):
            raise ValueError(f"unknown fixture: {fixture}")
        self._flows[name] = Flow(name, tags, fixture, run, doc or run.__doc__ or name, cell, save, example_args)

    def __getitem__(self, name):
        return self._flows[name]

    def __iter__(self):
        return iter(self._flows)

    def __len__(self):
        return len(self._flows)
