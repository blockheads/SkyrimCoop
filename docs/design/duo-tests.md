# Duo Scenario Authoring Guide

A scenario answers one question a player can check on two screens. Start with the
[requirements](../requirements/README.md). Use [GameTests](testing.md#in-process-game-flows)
for variations that need no Skyrim. Keep real input, live menus, animation, engine events and
save transitions in the duo. The [recordings and investigations](duo-investigations.md) explain
how earlier checks were measured.

## Running a scenario on Linux

From the checkout root, list the available names and inspect the launches before playing.

```sh
scripts/coop_test.py list
scripts/coop_test.py list --tag items
scripts/coop_test.py run native-chest --dry-run
scripts/coop_test.py run native-chest --offline
scripts/coop_test.py run native-chest
scripts/coop_test.py run --tag mounts
scripts/coop_test.py run --tag gate --shuffle --repeat 5
scripts/coop_test.py run --tag journey
scripts/coop_test.py run --tag matrix
scripts/coop_test.py run --tag known-gap
```

Listing, planning and offline tests leave the duo free. Each live launch waits its turn
for the shared duo, starts a fresh pair and stops its own games. The runner releases the
duo between rounds and repetitions. A failed shutdown stops the batch. Leave another
worker's games alone. The manual `duo --keep-running`, `scenario` and `stop` commands remain available for
[interactive investigation](testing.md). Use Steam 1.7.104. Release the duo before editing,
building or running offline tests.

Use the feature name to run its whole directory. Gate covers selected high-value interactions,
journey follows whole visits and matrix covers wide sweeps and rare races. Known gaps keep
the full expectation. Each candidate for gate admission needs five shuffled passes on **one
clean revision** of the game and harness. Look at `scripts/coop_test.py history --gate-ready`.
A partial round cannot qualify.

## Writing a scenario

Put one module in `scripts/coop_harness/scenarios/<feature>/`. Use a stable command name,
a snake_case filename and a one-sentence docstring that says what the players will see.
Preserve every `# recorded:` stamp from [record_export](repro-mcp.md) when editing or merging
a recording. Export creates a new draft and refuses to replace an existing one. For a
hand-written test, explain why the feature needs that approach.

This is a minimal example of the [chest pattern](../../scripts/coop_harness/scenarios/items/native_chest.py).

```python
"""Only the player who empties a chest gets its contents."""
from ...actions.chest import shared_chest
from ...common import SWEETROLL

# hand-written: compare both bags while the guest reads a live edit
NAME = "native-chest"
TAGS = ("inventory", "objects")
FIXTURE = "loaded"
CELL = "QASmoke"
REQUIREMENTS = ("features/items:R1", "party/each-players-own:R3")
TESTS = ("test_native_chest",)


def run(ctx):
    with shared_chest(ctx) as chest:
        bags = chest.snapshot_inventories()
        with chest.open("guest") as menu:
            chest.add(SWEETROLL, 3)
            menu.expect_listed(SWEETROLL)
            chest.expect_count(SWEETROLL, 3)
            menu.take_all()
        chest.expect_count(SWEETROLL, 0)
        bags.expect_change(SWEETROLL, guest=3, host=0)
```

Use `run(ctx)` as the first function. Put the player action and its consequence together.
Give distinct variations named rounds. A loop works when only the participants or data
change. The [shop](../../scripts/coop_harness/scenarios/items/native_barter.py) captures the
displayed price before each purchase. The [ride](../../scripts/coop_harness/scenarios/mounts/native_mounts.py)
follows both riders throughout the motion. The [journal](../../scripts/coop_harness/scenarios/world/native_quests.py)
distinguishes joining from advancing a quest. The [save](../../scripts/coop_harness/scenarios/session/party_save.py)
follows the same characters across reloads.

The registry discovers modules by directory. Choose `baseline` for a connected party,
`scene` for a staged scene, `saved-story` with `SAVE` for a story checkpoint or `loaded`
with `CELL` when the scenario starts the session. Scenes can also declare a save.
If another round needs a different launch, declare `ROUNDS` after its functions, for example
`ROUNDS = (Round("placed-pickup", placed_pickup, "loaded", cell="FortGreenwall01"),)`.
Every launch is required. A duplicate name rejects the entire scenario. Give each launch
a unique name and an entry point that works without
additional flags. Use module names in `TESTS` and numbered requirements or engine facts in
`REQUIREMENTS`.

## Actions, evidence and checks

- Use a small feature object when a shop, visit or ride owns state. Put shared player
  operations, staging, RPCs, menu paths, fixture IDs and cleanup in `actions/`. Keep
  feature logic out of `Session`. Choose host and guest names for both games and players.
- Stage only the preconditions. Drive the behavior under test with one real input.
  Use `evidence.until` to repeat a read up to a deadline and `evidence.check` to judge a
  single observation. Avoid sleeps, action retries and second reads for diagnostics.
- A wait's seconds are seconds of play (`pace.py`): below 60 frames a second it lasts longer, up to three
  times. What a player sees (a jump, how far a copy lags) keeps its limit at any frame rate. To play at a
  low one, launch with `DXVK_FRAME_RATE=24`.
- Read each bag on its owner's game. Read the guest's record on the host. A player copy
  shows worn pieces and hands. An NPC copy can hold inventory. A menu shows visibility
  and a container shows quantity.
- Capture a baseline and a specific change for both games. For transient motion use a
  complete trace including intervening frames. Agreement at rest alone can hide a missed
  input or a jump. Always close observers, menus and held inputs and restore settings in
  context managers. Use `errors.cleanup` for independent cleanup failures.
- Back every expectation with a pure function in `checks/`. Accept observations and
  return differences, such as `difference("merchant gold", after, before + price)`.
  Validate types before arithmetic. Raise `Missing` for an unavailable fact and use
  `compare_each` or `findings` to keep confirmed violations alongside missing readings.
  Check for an actual effect before comparing the games.

| Outcome | Evidence |
| --- | --- |
| PASS | The action and all required observations succeeded on every launch. |
| FAIL | A measured violation, a crash or a missing outcome with adequate evidence. |
| INCONCLUSIVE | Setup or required evidence was unavailable. |
| ERROR | The harness itself failed. The result includes the exception and a nonzero exit. |

A confirmed failure takes priority. The run folders under `build/coop-test/runs/` contain
the launch record, exact samples in `steps.jsonl`, logs and `result.json`. Multi-launch
results link each round to its evidence.

## Review checklist

- Can a player follow the setup, action and expected change by reading the scenario alone?
- Are the requirements, fixture, tags and recording origins correct? Does the
  [migration ledger](../../scripts/duo_scenarios.tsv) preserve the destination of each
  [audited](../audit/duo-scenario-review-2026-12-15.md) observation? Its observation column
  describes the original check. Apply the audit's corrections when requirements changed.
- Is there one implementation? Delete replaced helpers and registrations. Keep distinctive
  observations when combining cases. Require explicit approval for cuts, merges and gate changes.
- Do the offline tests exercise correct, wrong and missing observations, including cleanup
  on failure? Can the check catch both games doing nothing?
- Run the focused offline tests, `scripts/check_scenarios.py` and `scripts/check.sh`.
  Record pending live checks separately. Only a completed live run establishes a Skyrim result.
