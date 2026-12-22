"""The blacksmithing tutorial, which moves on when the player forges an iron dagger."""
from contextlib import contextmanager

from . import native_quests
from .inventory import bags, wait_menu
from .native_quests import SharedQuest
from .story import crafting_count
from ..checks import PLAYERS, crafting, inventory, quests, story
from ..checks.story import expected
from ..common import ACTIVATE_KEY, CRAFTING_LISTS, CREATE_YES, DOWN_KEY
from ..errors import Inconclusive, cleanup
from ..evidence import check, observing, until

FORGE, FORGE_FRONT = 0x10196F, 180  # in QASmoke, its smith's side south
TUTORIAL, DAGGER_STORY = 0x105385, 0x105389  # the story manager starts the second one when a dagger is forged
IRON_DAGGER, IRON_INGOT, LEATHER_STRIPS = 0x1397E, 0x5ACE4, 0x800E4
MENU_LEFT_KEY = 0x1E


@contextmanager
def smithing_lesson(ctx):
    """Both journals ask for an iron dagger, and the guest has the metal and leather for one."""
    tutorial = SharedQuest(ctx, "TutorialBlacksmithing", TUTORIAL)
    try:
        tutorial.host_resets()
        tutorial.host_sets_stage(10)
        tutorial.expect("the lesson asks for a dagger", lambda rows: quests.ready_at(rows, 10), setup=True)
        with observing("preparing the guest's materials"):
            ctx.player_command("guest", {"cmd": "strip"})
            for item in (IRON_INGOT, LEATHER_STRIPS):
                ctx.console_on("guest", f"player.additem {item:08X} 1")
        yield Lesson(ctx, tutorial)
    finally:
        native_quests.read(ctx, TUTORIAL, stop=True)
        with cleanup(ctx):
            tutorial.host_resets()


class Lesson:
    def __init__(self, ctx, tutorial):
        self.ctx, self.tutorial = ctx, tutorial
        self.before = check(ctx, "dagger counts before forging", self.daggers(),
                            lambda row: crafting.forged(row, row, 0), setup=True)
        tutorial.count_afresh()
        ctx.reset_quest_fragments()

    def daggers(self):
        return bags(self.ctx, IRON_DAGGER)

    def guest_forges_dagger(self):
        try:
            self.ctx.open_crafting_station("guest", FORGE, "forge", FORGE_FRONT)
            self._highlight_dagger()
            self.ctx.tap_key("guest", ACTIVATE_KEY)
            wait_menu(self.ctx, "guest", "MessageBoxMenu", True, 5, description="the forge asks whether to make it")
            self.ctx.presses_box_button("guest", CREATE_YES)
            until(self.ctx, "the forge made it", lambda: self.ctx.item_count("guest", 0x14, IRON_DAGGER),
                  lambda count: inventory.equals(count, self.before["guest"] + 1, "guest daggers"), 10)
        finally:
            with cleanup(self.ctx):
                self.ctx.leave_crafting_station("guest", "forge")

    def expect_only_guest_has_it(self):
        until(self.ctx, "only the guest has the dagger", self.daggers,
              lambda row: crafting.forged(self.before, row), 10)

    def expect_lesson_moved_on_once(self):
        """The story manager answers the craft on the host. The guest's game never answers it."""
        self.tutorial.expect("both journals move on once", lambda rows: quests.advanced_once(rows, 20))
        check(self.ctx, "only the host's story answered the craft",
              {who: self.ctx.quest_fragments(who, DAGGER_STORY) for who in PLAYERS}, quests.started_once)

    def _highlight_dagger(self):
        """Leave the first category for the dagger's own, then walk its list."""
        name = self.ctx.player_command("guest", {"cmd": "form", "form": IRON_DAGGER}).get("name")
        with observing("the forge's recipes"):
            count = crafting_count(self.ctx, "guest")
            entries = [dict(text=self.ctx.crafting_entries("guest", f"entryList.{index}.text")) for index in range(count)]
            target = crafting.recipe(entries, name)
            flag = crafting.whole(self.ctx.crafting_entries("guest", f"entryList.{target}.filterFlag"), "recipe flag")
        if not crafting.in_category(flag, self._category()):
            self._press("guest leaves the first category", MENU_LEFT_KEY, 1)
            category = self._category()
            seen = set()
            while not crafting.in_category(flag, category):
                if category in seen:
                    raise Inconclusive(f"No category for {name} among {sorted(seen)}")
                seen.add(category)
                self.ctx.tap_key("guest", DOWN_KEY)
                category = until(self.ctx, "the next category is highlighted", self._category,
                                 lambda now: story.changed(now, category), 3, setup=True)
            self._press("guest opens the dagger's category", ACTIVATE_KEY, 2)
        check(self.ctx, "the dagger can be made", self.ctx.crafting_entries("guest", f"entryList.{target}.enabled"),
              crafting.makeable, setup=True)
        self.ctx.select_crafting_entry("guest", target, count=count)

    def _category(self):
        with observing("the forge's categories"):
            return crafting.whole(self._lists("CategoriesList.selectedEntry.flag"), "category flag")

    def _press(self, label, key, state):
        self.ctx.tap_key("guest", key)
        until(self.ctx, label, lambda: self._lists("currentState"),
              lambda value: expected(value, state, "list state"), 5, setup=True)

    def _lists(self, path):
        return self.ctx.menu_var("guest", "Crafting Menu", f"{CRAFTING_LISTS}.{path}")
