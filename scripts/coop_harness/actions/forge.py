"""The blacksmithing tutorial, which moves on when the player forges an iron dagger."""
from contextlib import contextmanager

from . import native_quests
from .inventory import bags, open_menus, wait_menu
from .native_quests import SharedQuest
from ..checks import PLAYERS, crafting, inventory, quests, story
from ..checks.story import expected
from ..common import ACTIVATE_KEY, CRAFTING_LIST, CRAFTING_LISTS, CREATE_YES, DOWN_KEY, TAB_KEY, UP_KEY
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
            self._open_forge()
            self._highlight_dagger()
            self.ctx.tap_key("guest", ACTIVATE_KEY)
            wait_menu(self.ctx, "guest", "MessageBoxMenu", True, 5, description="the forge asks whether to make it")
            self.ctx.presses_box_button("guest", CREATE_YES)
            until(self.ctx, "the forge made it", lambda: self.ctx.item_count("guest", 0x14, IRON_DAGGER),
                  lambda count: inventory.equals(count, self.before["guest"] + 1, "guest daggers"), 10)
        finally:
            with cleanup(self.ctx):
                self._leave_forge()

    def expect_only_guest_has_it(self):
        until(self.ctx, "only the guest has the dagger", self.daggers,
              lambda row: crafting.forged(self.before, row), 10)

    def expect_lesson_moved_on_once(self):
        """The story manager answers the craft on the host. The guest's game never answers it."""
        self.tutorial.expect("both journals move on once", lambda rows: quests.advanced_once(rows, 20))
        check(self.ctx, "only the host's story answered the craft",
              {who: self.ctx.quest_fragments(who, DAGGER_STORY) for who in PLAYERS}, quests.started_once)

    def _open_forge(self):
        """Stand on the floor in front of it, press Activate, then enter its recipe list."""
        ctx = self.ctx
        ctx.place_before("guest", FORGE, 90, FORGE_FRONT, rise=30)  # higher is on top of the forge
        ctx.activate_ref("guest", FORGE, "forge")
        wait_menu(ctx, "guest", "Crafting Menu", True, 10, description="the forge's menu opens")
        self._expect_list("the categories take the keys", 1)
        self._press("the recipes take the keys", ACTIVATE_KEY, 2)

    def _leave_forge(self):
        """Tab out, answer each box with its first button and wait for the exit animation."""
        ctx = self.ctx
        menus = open_menus(ctx, "guest")
        for _ in range(6):
            if menus is None:
                raise Inconclusive("cannot read the guest's crafting menus")
            if "Crafting Menu" not in menus:
                break
            if "MessageBoxMenu" in menus:
                ctx.presses_box_button("guest", 0)
                menus = wait_menu(ctx, "guest", "MessageBoxMenu", False, 3, description="the box closes")
            else:
                ctx.tap_key("guest", TAB_KEY)
                menus = until(ctx, "the menu closes or asks to quit", lambda: open_menus(ctx, "guest"),
                              story.crafting_exit, 3)
        until(ctx, "the guest stands up from the forge", lambda: ctx.sit_state("guest", 0x14),
              lambda sit: expected(sit, 0, "sit state"), 30)

    def _highlight_dagger(self):
        """Leave the first category for the dagger's own, then walk its list."""
        name = self.ctx.player_command("guest", {"cmd": "form", "form": IRON_DAGGER}).get("name")
        with observing("the forge's recipes"):
            count = crafting.whole(self._recipes("entryList.length"), "crafting list length")
            entries = [dict(text=self._recipes(f"entryList.{index}.text")) for index in range(count)]
            target = crafting.recipe(entries, name)
            flag = crafting.whole(self._recipes(f"entryList.{target}.filterFlag"), "recipe flag")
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
        check(self.ctx, "the dagger can be made", self._recipes(f"entryList.{target}.enabled"),
              crafting.makeable, setup=True)
        self._select(target)

    def _select(self, target):
        """Each press must move the selection before the next one."""
        at = self._selected()
        while at != target:
            self.ctx.tap_key("guest", DOWN_KEY if at < target else UP_KEY)
            at = until(self.ctx, "the selection moves", self._selected,
                       lambda now: [] if abs(now - target) < abs(at - target) else [f"still on {now}"], 3)

    def _selected(self):
        with observing("the forge's selection"):
            return crafting.whole(self._recipes("selectedIndex"), "crafting index")

    def _category(self):
        with observing("the forge's categories"):
            return crafting.whole(self._lists("CategoriesList.selectedEntry.flag"), "category flag")

    def _press(self, label, key, state):
        self.ctx.tap_key("guest", key)
        self._expect_list(label, state)

    def _expect_list(self, label, state):
        until(self.ctx, label, lambda: self._lists("currentState"),
              lambda value: expected(value, state, "list state"), 5, setup=True)

    def _lists(self, path):
        return self.ctx.menu_var("guest", "Crafting Menu", f"{CRAFTING_LISTS}.{path}")

    def _recipes(self, path):
        return self.ctx.menu_var("guest", "Crafting Menu", f"{CRAFTING_LIST}.{path}")
