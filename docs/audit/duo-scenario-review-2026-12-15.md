# Duo scenario review, 2026-12-15

What stays of the duo suite, decided scenario by scenario against [the requirements](../requirements/README.md). 364
scenarios on `rewrite/handlers` were reviewed; **158 stay** (145 kept, 13 rewritten), 118 are merged into one of
those, 88 are cut. This document records the decisions before implementation. The
[migration ledger](../../scripts/duo_scenarios.tsv) maps each original name to its outcome.

The user made the decisions batch by batch, on 2026-12-14 and 2026-12-15. The last 79 were answered by Astra (GPT) at
the user's request, judging from the earlier answers; those say "Astra" and give its reason. The user approved them as
a whole, with two changes: `native-images` is cut and `native-save` is merged into `party-save`.

## How it was decided

- **Kept:** a bug that was really seen, a real quest, the journeys, the only check of something a player notices.
- **Cut:** a check of our internals (counters, log lines, ids), a state only the console makes, a fault nobody ever saw,
  what a fast test or another scenario already shows.
- **Merged:** near duplicates, a host and a guest version of one thing, small checks that fit one place. A scenario that
  covers a rule of its own stays its own.
- **Rewritten:** a good situation whose assertion is wrong. Where it contradicts a requirement, the requirement wins.
- **Matrix suite:** big sweeps and rare races staged by the harness. They run in the combined runs, not on every change.

Payment checks rewritten to the split price, and the other checks of requirements marked **new**, fail until the mod
does what the requirement says.

## What stays

Each entry: the decision, what the scenario does today, and what it takes in. "Gate" is the scenario's tag today.

### Combat (36)

- **`storm-call-bolts-reach-guest`**: rewrite (the only Storm Call scenario; keep one, both shouters). Purpose: a
  shout's storm shows on the other game. Host shouts, guest sees the lightning and hears the thunder. Today: Outdoors
  in Riverwood, host shouts three-word Storm Call, then guest shouts three-word Storm Call.
- **`party-aggro-host-first`**: keep, merged with party-aggro-guest-visible-control, guest-player-in-switched-combat
  and copy-regen-rate-in-combat into one aggro scenario, both ways. The NPC takes whoever hurt it most and stays there
  (combat R1); whoever it targets, both players are in combat (the-partys R7) and both games show the combat regen
  rate. Today: Host hits a 5000-HP host wolf with Firebolt first, then guest hits wolf 4 times with Firebolt. Takes
  in: `party-aggro-guest-visible-control`, `guest-player-in-switched-combat`, `copy-regen-rate-in-combat`.
- **`compass-enemies-on-guest`**: keep. Today: Host hits a staged wolf beside the guest to start a fight.
- **`death-spectate-guest`**: keep, merged with death-spectate-host: one scenario, both directions. Simplify the
  setup: kill the player by script (console) with the sword drawn, not a staged wolf fight. Today: Host wolf kills
  guest with sword drawn; guest spectates host in combat and tries cycle keys; host kills wolf; guest respawns, walks,
  and swings. Takes in: `death-spectate-host`.
- **`guest-loot-menu-follows-corpse`**: keep. Today: Host spawns Belethor, adds 3 sweet rolls, kills him; guest opens
  ContainerMenu on the corpse and takes worn Clothes leaving the menu open.
- **`kill-moves-cross`** (gate today): keep (both players kill-move each other at once, exactly one dies; gate).
  Today: Both 3-HP moving players swing swords at each other simultaneously so both start a kill move; winner walks
  backward.
- **`kill-moves-every`**: keep (the matrix; every ESM kill move, both players) · matrix suite. Add the kill-cam clock
  check from host-kill-move: a kill cam slows every game's clock together. Today: Runs kill_move_table exhaustively
  for every victim/weapon/side/perk row in kill_moves.json for guest and host.
- **`guest-summons-familiar`**: keep, merged with host-loads-active-summon (Astra did this): summon, then save and
  load with it active. Today: Guest casts Conjure Familiar (409782). Takes in: `host-loads-active-summon`.
- **`reanimated-npc-stands-on-copies`**: keep, merged with reanimated-npc-kept-on-rejoin: one zombie scenario, follow
  then rejoin. Today: Host kills a staged draugr (E9895), reanimates it with Dread Zombie while both watch, walks
  north 4 s so it follows, then kills it. Takes in: `reanimated-npc-kept-on-rejoin`.
- **`ragdoll-lies-as-host`** (gate today): keep as the ragdoll matrix (gate; matrix suite), with
  frozen-npc-corpse-rests-as-host as a row. How the body dies does not matter: rows are whose body (wolf, humanoid
  NPC, frozen NPC, a player) and who killed it (host, guest); each falls and rests alike, bone by bone, on both games.
  Today: Host casts Fireball at a restrained wolf until it dies; both games watch the ragdoll fall and settle. Takes
  in: `frozen-npc-corpse-rests-as-host`, `knockdown-front-and-back`.
- **`native-death`**: keep if it works (death across loads: the wipe, a reload mid-death, a dead guest through a door,
  what revival restores); not from a real bug. Today: Guest readies Firebolt and timed blessing, dies; host saves
  Journal checkpoint and dies; after 12 s wipe hold host loads checkpoint, then reloads mid-death and uses inn door.
- **`guest-respawns-beside-host-at-wall`**: keep (real bug). Today: Host stands with an outer wall <100 units east in
  the Sleeping Giant Inn; guest dies (player.kill) and respawns after 10 s.
- **`spectator-watches-kill-move`**: keep, as a death/spectating test (the camera keeps the view through a kill move).
  Today: Guest dies (player.kill) and spectates host while host kills a 3-HP restrained wolf with a sword kill move.
- **`guest-eye-is-hosts`**: keep (stealth R2, in a fight). Today: Guest (in god mode) hits a staged Andurs 3 times
  while host stands 700 units away; Andurs fights back.
- **`journey-dungeon-trip`**: keep (journeys are good); fix the shared chest gold assert (line 347), the opposite of
  the-partys R5. Today: Party fast-travels, uses inn door, guest trips Kolbjorn plate, host melee-kills and guest
  loots wolf, guest spell-kills wolf, guest loots chest, and quest stages 15/20 sync.
- **`client-melee-kill-credit`**: keep (the one kill-credit test: the guest kills, the host credits the guest). Today:
  Guest swings an iron sword at a restrained host wolf until it dies. Takes in: `xp-stays-personal`.
- **`flames-client-hits-host-npc`**: keep, as the one guest-Flames test; fold in burning-shows-on-copy. Checks: the
  host sees the guest cast, Lydia loses health once, both games show the same health and the burning. Today: Guest
  casts held Flames stream at a restrained host Lydia. Takes in: `burning-shows-on-copy`.
- **`scythes_hurt_both`**: keep, merged with darts_hurt_puller and flames_hurt_both into one "a trap set off by one
  player hurts the other" scenario; blades, scripted darts and the flame-jet spell stay as rounds. Review the setup:
  valuable, but unsure how well it is staged. Today: In Bleak Falls Barrow, one player stands on the swinging-blades
  trigger box (86018) while the other stands in the blades (3AC33-3AC37), 2 rounds each for host and guest. Takes in:
  `flames_hurt_both`, `darts_hurt_puller`, `statue-fires-at-client`.
- **`spike_wall_hurts_both`**: keep (real bug: the wall only stepped with the host near). Review the setup: valuable,
  but unsure how well it is staged. Today: In Bleak Falls Barrow, guest steps on the spike-wall pressure plate (567F2)
  4 times with host away, then host does the same 4 times.
- **`warehouse_traps_hurt_both`**: keep (the trap matrix) · matrix suite. Review the setup: valuable, but unsure how
  well it is staged. Today: In WarehouseTraps, guest and host trigger fire-plate hazard (62865), falling rocks
  (7998B/7998C), swinging mace (247A9), log lean-to pulled by host (78EE0), and poison-gas plate (FDA6B).
- **`enchanted-npc-pools-match-owner`**: keep. Today: Host spawns restrained Onmund wearing his magicka-fortifying
  enchanted outfit.
- **`names-in-every-case`**: keep, simplified. Today: Checks names at join, after travel to Bannered Mare, after
  forcing Hulda into alias Petra, after guest disconnect/rejoin, after showracemenu rename, after host load, and
  across guest death/respawn.
- **`native-pairs`**: keep (the one real mouse-input kill move, then walk and sheathe). Today: Guest draws iron sword
  and clicks attack on a restrained 3-HP host wolf in QASmoke, then walks back and sheathes.
- **`friendly-fire-guest-lands-once`**: keep, merged into one "friendly fire" scenario (gate), with
  friendly-fire-host-lands-once, kill-move-kills-guest, kill-move-runs-full-length, friendly-fire-kill. Part 1: each
  player hits the other with a sword, an arrow and Firebolt; each lands once, nobody turns hostile. Part 2: one player
  kills the other, a plain sword kill then a kill move; both chats name the killer; no death before HitFrame. Today:
  Guest hits host copy once each with an iron sword, an iron arrow, and a Firebolt. Takes in:
  `friendly-fire-host-lands-once`, `friendly-fire-kill`, `kill-move-kills-guest`, `kill-move-runs-full-length`.
- **`fus-ro-dah-guest-hits-host`**: keep, merged with fus-ro-dah-host-hits-guest: one scenario, both directions.
  Today: Guest charges and casts 3-word Unrelenting Force at host copy; after getting up, host walks forward. Takes
  in: `fus-ro-dah-host-hits-guest`.
- **`shout-disintegrates-lying-host`**: keep (real freeze bug). Today: Enables DLC2BlackBookReward3, pushes host into
  a ragdoll at 10 HP, and guest casts three-word Unrelenting Force at the lying host.
- **`host-cannot-loot-guest`** (gate today): keep. Today: Guest names character in race menu, gets iron sword, and
  dies while host holds respawn; host activates dead guest copy.
- **`guest-drags-dead-host`**: keep, merged with host-drags-dead-guest: one scenario, both directions. Today: Guest
  kills host (with respawn held), grabs host's dead body with E, walks back 1 s, and releases. Takes in:
  `guest-drags-host-corpse`, `host-drags-dead-guest`.
- **`client-beast-form-stays-client`** (gate today): keep, merged with host-beast-form-stays-host: one werewolf
  scenario, both directions. Today: Guest activates Beast Form power to turn into a werewolf, then reverts via
  PlayerWerewolfQuest stage 100. Takes in: `host-beast-form-stays-host`.
- **`guest-vampire-lord`**: keep. Today: Starts two fresh QASmoke games; guest transforms into Vampire Lord via shout
  key, toggles sneak to hover, then uses Revert Form while host watches.
- **`personal-scripts`**: keep, merged with vampirism-kept-across-rejoin, then clean up and simplify (never run in
  game). One path: turn vampire, host stays mortal, rejoin keeps it, the cure works on the guest alone. Today: Guest
  contracts Sanguinare Vampiris, turns stage-1 vampire, leaves to solo and rejoins host record, advances hunger to
  stage 2, then host runs Falion's cure (VC01 200). Takes in: `vampirism-kept-across-rejoin`.
- **`shrine-blesses-client`**: keep. Today: In the Temple of the Divines, host and guest each activate a different
  shrine.
- **`guest-angers-ally-party-enemy`**: keep (R7 begun by a blow). Today: Guest punches a staged Lydia 6 times while
  host stands 800 units away.
- **`host-dies-guest-still-fought`**: keep, drop the "copy combat refused" counter check (the only test of no respawn
  while the party fights). Today: In the Sleeping Giant Inn, host starts Orgnar fighting host, runs startcombat on
  guest's copy, adds guest's copy to Orgnar's targets, kills host, then stops combat.
- **`guest-trips-platform-guard`**: keep (R7 begun by a script; a real bug). Today: At Solitude's execution, host
  stands beside the platform guard while guest steps onto the platform trigger (DAB6C) and walks away toward Beirand.
- **`vilkas-counts-client-hits`**: keep. Today: Host starts Companions trial (C00 stage 20, C00VilkasTrainingQuest
  stage 10); guest equips iron sword and hits Vilkas 3 times.

### Dialogue (23)

- **`dialogue-witness`**: keep as the one "talking leaves the other player free; it joins at the same step" scenario,
  with dialogue-pick-reaches-host and dialogue-guest-exits-alone (its exit step: Tab on the list, Tab during a line).
  Today: In fresh Riverwood, host faces Lydia in first person; guest talks to Lydia's copy; host turns >150 deg by
  mouse, walks >250 units away, waits 600 frames, joins, presses Tab, guest presses Tab, then guest recruits Lydia.
  Takes in: `dialogue-guest-exits-alone`, `dialogue-pick-reaches-host`.
- **`guest-crosshair-skips-leaning-npc`**: keep (a real bug); the name should say the crosshair finds a leaning NPC.
  Today: Both players go to Riverwood Trader and stand facing Lucan Valerius while he leans on his counter (sit state
  3).
- **`journey-town-visit`**: keep, a journey; rewrite its fine check: the fine is a party payment, split (party-payment
  R4). Today: Guest talks to Belethor and buys an item, gets arrested and pays a fine, runs a shared wait, then host
  saves, advances state, and loads the earlier save.
- **`dialogue-options-are-the-hosts`**: rewrite the payment check: the coin is a party payment (party-payment R4).
  Today: With 10g each, guest talks to Brenuin and picks Give Coin; then with 0g each, guest talks to Brenuin again.
- **`dialogue-options-are-the-partys`** (gate today): keep. Today: With MS13 at stage 60 and guest holding Golden
  Claw, guest talks to Lucan, host joins, guest asks about Lucan's trouble, then picks its claw-found line.
- **`dialogue-said-once-line`**: keep. Today: Guest asks Hulda about the College (say-once), leaves, talks again with
  host joining; then guest gives Brenuin a coin (4h reset), leaves, and talks again.
- **`dialogue-hover-while-guest-picks`**: keep as the one "the mouse hover is yours, the highlight is everyone's"
  scenario, with dialogue-mouse-highlight-stays-shared, dialogue-resting-cursor-keeps-party-highlight,
  dialogue-joiner-keeps-party-highlight and the Ivarstead mouse pair (a hover sweep, then a click). Today: Both
  players enter dialogue with Andurs; host sweeps mouse across options for 3 rounds while guest presses E after 3 host
  highlight moves. Takes in: `dialogue-joiner-keeps-party-highlight`, `dialogue-mouse-highlight-stays-shared`,
  `dialogue-resting-cursor-keeps-party-highlight`, `guest-ivarstead-fine-mouse-sweep`, `guest-ivarstead-jail-mouse`.
- **`dialogue-question-answered-by-who-can`**: keep as the one "whose line" scenario (dialogue R4: listed for all,
  picked only by its player), with dialogue-same-topic-mouse-picks-info: the host's pick of the guest's line is
  refused, the menus recover, the guest's pick (keys and mouse) is said. Today: Sets guest race to Breton (host Nord);
  guest talks to Onmund, host joins, guest asks about few Nords; host tries to pick the Breton-only answer, then guest
  picks it. Takes in: `dialogue-same-topic-mouse-picks-info`.
- **`dialogue-competing-picks-recover`**: keep: one click wins, the line is said and paid once, both menus recover.
  Today: Both talk to Brenuin; concurrently host clicks a non-coin option while guest double-clicks the coin option
  with real mouse input.
- **`dialogue-guest-barter-return-accepts-choice`** (gate today): keep as the one "barter is the picker's, and the
  conversation goes on after" scenario, guest side only, with dialogue-host-barter-return-accepts-choice and
  dialogue-guest-placed-barter-reopens; keeps the gate. Today: Guest talks to placed Belethor, picks barter, buys an
  item, closes BarterMenu, then picks barter again in the same conversation and buys a second item. Takes in:
  `dialogue-guest-placed-barter-reopens`, `dialogue-host-barter-return-accepts-choice`.
- **`native-gift`**: keep as "a gift menu is the asking player's", with native-supplies (one give, one take). Today:
  Host starts Valdr's quest at stage 10; guest talks to Valdr's copy, picks the potion lines, and gives him a healing
  potion via GiftMenu. Takes in: `native-supplies`.
- **`npc-looks-at-guest-talker`**: keep as "the NPC faces whoever is talking", with npc-turns-body-to-guest-talker
  (head and body). Today: Guest talks to host's Lydia; host joins the conversation and guest presses Tab to leave.
  Takes in: `npc-turns-body-to-guest-talker`.
- **`dialogue-npc-starts`** (gate today): keep. Today: Host force-greets Lydia; closes; guest talks to Hulda while
  host opens Journal Menu, then Lydia force-greets again; closes; Lydia force-greets a third time.
- **`native-followers`**: keep, with follower-guest-recruits folded in (Lydia actually walks after the guest). Today:
  Guest recruits Lydia and a wandering dog; host commands Lydia to Wait then Follow; guest opens Lydia's Trade menu
  and then Dismisses her. Takes in: `follower-guest-recruits`.
- **`follower-anchor-dies`**: keep. Today: Guest recruits spawned Lydia, guest dies via player.kill, then respawns.
- **`follower-travels-with-anchor`**: keep (the only followers R4 test: the guest's follower comes through a door the
  guest leads). Today: In the Sleeping Giant Inn, guest recruits Lydia and activates the inn's exit door, pulling the
  host outside.
- **`dialogue-guest-leaves-mid-line`**: keep as the one "a player leaves mid-line" scenario, with
  dialogue-lucan-claw-under-stress: no crash, no doubled voice, the quest advances once. Today: Guest talks to Andurs,
  picks a long line, leaves to main menu mid-line and rejoins; then both talk to Andurs, host picks a line, guest
  leaves mid-line, host exits, and guest rejoins. Takes in: `dialogue-lucan-claw-under-stress`.
- **`copy-ends-voice-line`**: keep. Today: Host activates spawned restrained Lydia so she greets him.
- **`no-prompt-over-players`**: keep. Today: Host aims at guest copy; guest aims at host copy standing, then sneaking.
- **`dialogue-picker-gets-speech-experience`**: keep, with dialogue-picker-trains: what a player does in dialogue is
  its own (Speech XP, training); drop the achievement log-line check. Today: Sets host Speech 30, guest Speech 45, and
  guest Bribes/Intimidations >= 1; guest persuades Ungrien, then host persuades a fresh Ungrien. Takes in:
  `dialogue-picker-trains`.
- **`quest-gold-turn-in-guest`**: keep as "a quest's reward is the whole party's, once": one round each for gold
  (this), an item, a perk and skills; rewrite the claw check: the quest item goes from every player, not only the
  guest (the-partys R4). Today: Host prepares The Golden Claw (MS13) at stage 60 with claws in both bags; guest talks
  to Lucan's copy and turns in the claw. Takes in: `quest-perk-turn-in-guest`, `quest-skills-turn-in-guest`,
  `party-reward-reaches-everyone`.
- **`party-buys-house-guest`**: rewrite as the one "what one player buys is the party's" scenario in Whiterun, every
  price split between the players (party-payment R4): the guest buys the house and the host uses it; the host rents
  the room and the guest sleeps in it. Today: Guest talks to Proventus in Dragonsreach and buys Breezehome; host
  unlocks the front door, takes all from a container, and sleeps in the bed. Takes in: `party-buys-house-host`,
  `party-rents-room-guest`, `party-rents-room-host`.
- **`story-animation-event-reaches-guest`**: keep (quest scripts do this to "the player"). Today: Host calls
  Debug.SendAnimationEvent(guest_copy, "BleedOutStart") and then "BleedOutStop" via script.

### Items (22)

- **`guest-container-theft-and-fine`**: keep, separate. Today: With host invisible and Orgnar watching, guest carrying
  1 unowned sweet roll takes all from Orgnar's owned chest (3 sweet rolls + 100 gold) and pays fine; then tests unseen
  theft with tdetect.
- **`guest-hidden-theft-host-seen`**: keep (real bug). Today: In Sleeping Giant Inn, host stands in Orgnar's view
  while guest sneaks unseen behind a closed room door and takes 100 gold from Orgnar's chest.
- **`guest-lockpick-party-alarm`**: keep. Today: Host locks Orgnar-owned SMALL_CHEST with host invisible and Orgnar
  watching guest; guest opens Lockpicking Menu, runs lock_check twice, then tests unseen theft with tdetect.
- **`guest-guard-arrest-fine`** (gate today): rewrite the payment check: the fine is a party payment, split
  (party-payment R4, dialogue R8); otherwise a good test, keeps the gate. Today: With host invisible and a Whiterun
  guard watching, guest takes all from guard's chest; guard forces arrest dialogue and guest picks pay fine with keys.
- **`guest-guard-arrest-jail`**: keep. Today: With host invisible and a Whiterun guard watching, guest takes all from
  guard's chest; guard forces arrest dialogue and guest picks jail with keys; cleanup runs serveTime.
- **`held_copy_shown_again_frees_no_list_twice`**: keep, matrix suite (Astra: Wilhelm's outfit caused a real guest
  crash on reload. Keep the double-free check in the matrix suite). Today: Enables heap double-free recording, moves
  party to Vilemyr Inn (Wilhelm's copy wears a leveled outfit item beside an unworn twin), returns to QASmoke, and
  host reloads party.
- **`native-chest`**: keep, with both list-follows-changes tests: an open list shows what is added and drops what is
  taken, whoever does it. Today: In QASmoke, guest opens chest while host adds 3 sweet rolls, guest uses Take All;
  host refills 2 while closed, guest reopens to see refill, then host uses Take All. Takes in:
  `host-saves-with-guest-menu-open`, `guest-chest-list-follows-changes`, `host-chest-list-follows-changes`.
- **`guest-container-take-keeps-extra-data`** (gate today): keep, keeps the gate. Today: Host gives itself the
  heirloom sword (tempered, enchanted, named) and stores it in SMALL_CHEST; guest opens ContainerMenu, selects it by
  name, and presses Activate.
- **`guest-swaps-armor-after-join`**: keep (from a playtest). Today: Guest equips Iron Armor, leaves to main menu,
  rejoins, then opens TweenMenu/InventoryMenu with keys and equips Hide Armor.
- **`guest-pickpockets-lucan`**: keep. Today: Host gives Lucan 2 sweet rolls; guest pickpockets 1 sweet roll uncaught,
  then 1 sweet roll caught.
- **`world-changes-reach-guest`** (gate today): keep, matrix suite (Astra: Doors, objects and chests change in
  different ways. Keep the full sweep in the matrix suite, off the gate). Today: Host applies each console reference
  mutation in WORLD_CHANGES (disable/enable, move, rotate, scale, lock, open, items, owner) and placeatme creation,
  then reverts each.
- **`guest-loots-hosts-roll`**: keep as the one "random loot is the same for everyone" scenario, with
  placed-leveled-items-are-hosts. Today: In Sleeping Giant Inn, guest opens the reachable container with the most
  leveled entries and presses Take All. Takes in: `placed-leveled-items-are-hosts`.
- **`host-enchantment-knowledge-control`**: keep (Astra: Use one restart to check both discoveries on load and after
  rejoining, with personal knowledge kept separate). Today: Host uses an Arcane Enchanter Crafting Menu to disenchant
  a Fire Damage sword, saves via console, restarts host process from that save, hosts again, and guest rejoins. Takes
  in: `host-ingredient-knowledge-control`.
- **`native-barter`**: keep, with guest-barter-follows-merchant-stock. Today: Host and guest both open Belethor's
  BarterMenu in Whiterun and buy sweet rolls with real menu keys in order (guest, guest, host, guest). Takes in:
  `guest-barter-follows-merchant-stock`.
- **`golden-claw-party-tag`**: keep, with arvels-journal-guest-loots. Today: On LateOutsideHelgen, host sets MS13
  stages 10 and 30, stages and kills Arvel, and guest loots Arvel's corpse. Takes in: `arvels-journal-guest-loots`.
- **`guest-items-reach-quest-count`**: rewrite: both players hold some and the quest counts them together (the-partys
  R4, new). Today: Host sets Ingun's quest (0x53308) to stage 20 and places Nightshade; guest picks it up and then
  drops it.
- **`quest-dresses-every-player`**: keep (the only quest that puts clothes on the player). Today: Boots duo with
  Alternate Start mod, sets Solitude ship choice and sets ARTHLALRumorsOfWarQuest stage 1 (runs Player.EquipItem on
  fine clothes).
- **`guest-crime-flags`**: keep (the only test of assault as a crime: NPCs turn on the guest, the fine clears it).
  Today: Host sets/clears SECOND_HOLD enemy flag (guest tries clearing it); with host invisible, guest assaults
  Orgnar, a fresh Whiterun NPC sees guest, then guest pays fine.
- **`guest-theft-warned`**: keep as the bar-theft scenario, with guest-theft-at-bar-bounty, guest-theft-bounty-message
  and guest-theft-aggro. The guest steals off Orgnar's bar in sight: a warning and the item taken back; with warnings
  spent, the party's bounty on both games, its HUD line on both, and the witness goes after the guest, not the host.
  Today: In Sleeping Giant Inn with warnings set to 0 and host 700 units away, guest aims at the bottle on Orgnar's
  bar in Orgnar's sight and taps E. Takes in: `guest-theft-aggro`, `guest-theft-at-bar-bounty`,
  `guest-theft-bounty-message`.
- **`sword-box-asks-client`**: keep (a script that asks who the player is as it runs). Today: In Rebel's Cairn, guest
  carrying Halldir's Staff and Red Eagle's Sword activates the sword box to open the secret door, then activates the
  sword in the stone to take it back.
- **`relief-takes-client-relics`**: keep (a script that stored the player when its area loaded). Today: In Volunruud
  at stage 10, guest carrying the ceremonial axe activates the relief door.
- **`guest-guard-arrest-resist`**: rewrite: the host stays visible; the guard turns on the whole party (the-partys
  R6/R7) and fights the guest first (the nearest, which-player R1 rung 3). Today: With GodMode, host invisible and a
  Whiterun guard watching, guest takes all from guard's chest; guard forces arrest dialogue and guest picks resist
  arrest with keys.

### Mounts (6)

- **`guest-horse-in-trap`**: keep, group with the mount tests. Review the setup: valuable, but unsure how well it is
  staged. Today: In Riverwood, guest mounts a spawned horse and rides it onto a bear trap placed ahead by the host.
- **`riders-hit-through-each-other`**: keep, group with the mount tests. Today: Host mounts a horse, guest rides as
  passenger, frozen wolf stands beside them; host swings an iron sword 4 times, then damages guest to 3 HP and swings
  3 more times.
- **`party-buys-horse-host`**: rewrite, group with the mount tests: the price is split (party-payment R4), and it ends
  once the guest is on the horse with no bounty (no ride out of the stable, which is its flaky part). Today: Host
  talks to Skulvar at Whiterun Stables and buys a horse; guest then activates, mounts, rides out, and dismounts the
  horse's copy.
- **`native-mounts`**: keep as the one riding scenario, on the Whiterun plains, with host-rides-horse,
  guest-rides-host-horse, party-shares-a-horse (its every-frame smoothness check runs throughout) and
  guest-rides-across-border (one drive crosses a cell border); takes the gate from guest-rides-host-horse. Today:
  Spawns a horse in Riverwood; host mounts, guest boards as passenger, host drives 300u, guest then host dismount;
  repeats with guest driving and host as passenger. Takes in: `guest-rides-host-horse`, `host-rides-horse`,
  `party-shares-a-horse`, `guest-rides-across-border`.
- **`native-mounted-join`**: keep, group with the mount tests. Today: Host spawns and mounts a horse solo in
  Riverwood, then starts hosting and guest joins; guest boards as passenger, host drives 300u, guest then host
  dismount.
- **`two-players-race-for-horse`**: keep, group with the mount tests. Today: In Riverwood with 150ms line delay, host
  and guest press E on the same horse on the same frame; host then dismounts.

### Movement (18)

- **`party-travel-mounted-guest`**: rewrite: real party travel, and always check the horse arrives with its rider (the
  only duo test of mounts R4). Today: Guest mounts host horse in Riverwood, then both games run coc to RIVER_CELL and
  guest dismounts if still riding.
- **`copy-unloads-with-stored-package`**: keep, matrix suite (a real guest crash: the combined runs). Today: In
  Riverwood, harness stores an interrupt package pair on a non-persistent guest NPC copy, applies do-nothing package,
  promotes it, runs form_save, travels to QASmoke, runs pcb, and demotes the alias owner.
- **`copy_deleted_while_clips_load`** (gate today): keep, with instant_clip_load_replaced; off the gate, matrix suite
  (a rare race: the combined runs). Today: Holds clip loads on guest, triggers a turn-to-walk clip load on a spawned
  NPC copy via force_greet, then deletes the host NPC while the load is queued. Takes in:
  `instant_clip_load_replaced`.
- **`keyboard-carry`**: keep, with host-cannot-take-guest-hold folded in. Today: In Sleeping Giant Inn, guest holds E
  to grab a tankard, walks backward (S) and turns; host holds E on the carried tankard, then taps E. Takes in:
  `host-cannot-take-guest-hold`.
- **`journey-first-session`**: keep, a journey; rewrite its return check: the returning guest arrives beside the host,
  not where it left (travel R3). Today: Guest quits to main menu, joins creating a new character, arrives beside host,
  takes a Sweet Roll from SMALL_CHEST via ContainerMenu, quits to main menu, and rejoins picking the kept character.
- **`native-tools`**: keep as the one "chat and dev tools" scenario, simplified, with chat-reaches-everyone,
  guest-console-teaches-own-word and guest_console_spawns_and_world_sync. Chat: Esc drops a draft, lines show under
  both names, typing does not walk. Commands: /settime, /spawn, /weather reach everyone. The guest's console acts on
  its own player (teachword) and its placeatme/disable reach the host. Today: Guest walks with W, opens chat, releases
  W, types draft and presses Esc; host runs /settime and /spawn wolf 2, guest runs /weather rain and /spawn wolf.
  Takes in: `guest-console-teaches-own-word`, `chat-reaches-everyone`, `guest_console_spawns_and_world_sync`.
- **`party-world-map-markers`**: keep as one "find each other" scenario, simplified, with party-compass-markers: map
  and compass markers. Today: Party visits Riverwood and Sleeping Giant Inn; each player opens World Map (while the
  other strafes outdoors) and toggles Local Map. Takes in: `party-compass-markers`.
- **`npc-counter-copy-falls-back-in`**: keep (the only rejoin mid-animation). Today: Party visits Lucan's shop at
  noon; guest leaves and rejoins while Lucan leans at his counter, then watches two arm crossings.
- **`copy-poses-every-frame-guest`** (gate today): keep as the one "movement course" scenario (walk, run, strafe,
  curve, jump), with copy-strafes-with-host and copy-jumps-smoothly-guest; keeps the gate. Today: Guest walks, runs,
  strafes, and curves in third person by real input while host watches its copy. Takes in:
  `copy-jumps-smoothly-guest`, `copy-strafes-with-host`.
- **`copies_follow_owners_graphs_in_town`**: keep, matrix suite (2 minutes: the combined runs, not every change).
  Today: Stages an unfrozen dog in Whiterun midday market and watches all town NPCs and the dog for 120s. Takes in:
  `guest_shows_only_hosts_npcs`.
- **`copy-worker-drives-furniture`**: keep (the only NPC driving a moving object). Today: Party visits Riverwood and
  waits for Hod to work the sawmill (71DFC).
- **`furniture-client-player`** (gate today): keep. Today: Guest enters QASmoke's cooking spit (moveto) and then
  activates it to leave.
- **`npc-copies`**: keep as the one "load in, and every actor is right" scenario, in Riverwood and its inn, takes the
  gate. Join: each NPC once, same name and level, the guest's own spawn hidden; seated NPCs sit with the right objects
  and get up without shaking; feet match their speed and nobody streaks across the screen after a door and back; the
  guest leaves: its NPCs carry on; it rejoins and quits at once: no crash, nothing left behind. Absorbs
  npc-copies-exterior, leveled-placed-npc-is-hosts, released-copy-takes-up-its-ai, npc-fast-leave,
  seated-owner-copy-sits (with its two), actors-walk-after-arrival (with its one). Today: Guest spawns a local chicken
  in Sleeping Giant Inn before joining; after join, host spawns a chicken and moves Orgnar +96u; stays joined 15s,
  then guest disconnects. Takes in: `actors-walk-after-arrival`, `copies_keep_place_on_arrival`,
  `copy-leaves-furniture-steady`, `npc-fast-leave`, `released-copy-takes-up-its-ai`, `copy_holds_furniture_prop`,
  `seated-owner-copy-sits`, `npc-copies-exterior`, `leveled-placed-npc-is-hosts`, `wildlife-takes-hosts-pick`.
- **`sneak-client-player`** (gate today): keep, not a gate. Today: Guest toggles Sneak on, holds for 1s, then stands
  up.
- **`other-player-looking-leaves-eye-hidden`**: keep (stealth R2, the other player is no watcher). Today: Both players
  sneak facing each other for 120 frames; then each player in turn sneaks while the other stands and faces them within
  400u.
- **`party-conditions`**: keep. Today: Spawns Lydia in Riverwood and moves host 1100u away (guest near), guest 1250u
  away (neither near), then host 100u away (host near).
- **`elder-scroll-vision-reaches-party`**: keep. Today: From LateAfterElderKnowledge save, host runs setstage MQ206 20
  to trigger the Elder Scroll vision MoveTo.
- **`greybeards-scene-casts-party`**: keep. Today: From LateAfterDragonRising save, host runs setstage MQ105 270 to
  start the Greybeards scene casting the player.

### Physics (7)

- **`guest-drop-reaches-host`** (gate today): keep as the one drop and pick-up scenario, run both ways, with
  host-drop-reaches-guest and placed-pickup; keeps the gate. Today: Guest receives an enchanted, tempered, renamed
  iron sword, drops it, waits for rest, and host activates to pick it up. Takes in: `placed-pickup`,
  `host-drop-reaches-guest`.
- **`guest-push-mixed-like-vanilla`**: keep as the physics-like-vanilla matrix (matrix suite). Rows: who acts (host,
  guest) x what: walk into a line, walk through a grid, carry into a pile, drop onto a pile / bottles / wheels,
  release off a stack. Each lands in vanilla's measured ranges and rests within 2u on both games. Today: Guest walks
  straight into a cheese wheel, cabbage, and bucket in a line across 3 rounds. Takes in:
  `guest_drops_on_bottles_like_vanilla`, `guest_drops_wheel_on_wheels_like_vanilla`, `guest_pile_release_falls`,
  `host-push-mixed-like-vanilla`, `guest-carries-into-pile-like-vanilla`, `guest-tavern-like-vanilla`,
  `guest_drops_on_pile_like_vanilla`, `host-carries-into-pile-like-vanilla`, `host-tavern-like-vanilla`.
- **`guest-holds-into-npc`**: keep, merged with host-holds-into-npc: one scenario, both ways (real bug: a held bucket
  pressed into an NPC never clips through, 30 s). Today: Guest grabs a bucket, walks with it, swings it into Lydia's
  copy, and presses it against her for 30s. Takes in: `host-holds-into-npc`.
- **`native-physics`**: keep as the baseline physics test, with host-sets-down-item and
  guest-throw-lands-where-thrown: grab, set down, throw; each rests the same on both games. Today: In Sleeping Giant
  Inn, guest holds E to grab a tankard, lifts it 20+ units, taps E to drop it, and waits 1s after rest. Takes in:
  `guest-throw-lands-where-thrown`, `host-sets-down-item`.
- **`player-equipment-guest`** (gate today): keep as the one "what anyone wears and draws shows on the other game"
  scenario (the guest, the host by the R key, Lydia), with input-keyboard-draw and npc-equipment-lifecycle; no other
  duo test checks it; keeps the gate. Today: Guest equips an iron sword, draws it, sheathes it, and unequips it. Takes
  in: `npc-equipment-lifecycle`, `input-keyboard-draw`.
- **`alias-item-guest-drops`**: keep as the one "a quest item is everyone's" scenario: pick up, drop, sell and buy
  back, taken by a script; only the seller gets the gold (each-players-own R4). Today: Host forces a placed bucket
  into MS13's ArvelsJournal alias; guest picks it up, drops it, and picks it up again. Takes in:
  `party-item-removed-by-script`, `party-item-sold-guest`, `party-quest-item-guest`.
- **`dropped-item-handed-back`**: keep as "a player's own drop stays its own", with dropped-item-guest-takes. Today:
  Host drops an iron dagger beside unfrozen Orgnar, who picks it up and hands it back via WIRemoveItem02's script.
  Takes in: `dropped-item-guest-takes`.

### Session (19)

- **`first-time-join-by-invite`**: keep (Astra: Create a character by Steam invite, check the starter outfit and
  spells, then return as that character). Today: Guest at Main Menu accepts a Steam invite, creates and names Rinara,
  host saves, guest leaves and restarts at Main Menu, then accepts a second Steam invite picking the kept character.
- **`guest-joins-by-invite`**: keep (Astra: Accept an invite during solo play, see each other in the party and leave
  the host playing). Today: Using two real Steam accounts, host invites loaded guest over Steam; guest accepts,
  joins, and later leaves the Steam session.
- **`join-wait`**: keep (Astra: The guest sees why dialogue delays joining and can cancel back to an unchanged,
  playable solo game). Today: Host enters dialogue with Orgnar to block saves; guest starts join, picks bring,
  presses Tab during the save wait, then presses Esc to cancel.
- **`loaded-save-hosts-then-joins-friend`**: keep (Astra: A player hosting alone must be able to leave that session by
  accepting a friend's invite). Today: Guest saves and loads a solo game, hosts alone on Steam by inviting host, then
  accepts host's Steam invite instead and leaves.
- **`guest-brings-character-into-hosts-world`** (gate today): rewrite (Astra: Keep the character checks and replace
  the gap with arrival on the host's spot without a shove). Today: Guest starts a fresh solo game (coc QASmoke), sets
  level 9, adds Armsman perk, Firebolt spell, and iron sword, then joins host picking bring. Takes in:
  `native-arrival`.
- **`guest-picks-character-at-join`**: keep (Astra: Switch between kept, imported and new characters and check the
  name and level shown match who enters). Today: Guest leaves to Main Menu, rejoins picking its kept character;
  leaves, loads a planted solo save, joins picking bring as a second character in host's world; leaves and rejoins as
  its first character. Takes in: `create-guest`.
- **`guest_keeps_own_state_on_reload`**: keep (Astra: Use the guest's hotkey after quickload and check personal
  favourites and effects again after rejoining). Today: Guest toggles 3rd person (f) and walk (Caps_Lock), casts a
  blessing, damages health, adds iron sword, stages spell/item favorites and hotkeys (host stages different favorite);
  host quickloads party; guest presses hotkey 1; guest disconnects and rejoins.
- **`party-save`**: keep (Astra: Exercise Journal saves, overwrite and door autosave, then verify a solo overwrite
  keeps the absent guest's character). Today: Host saves and reloads a live party via Journal new, Journal overwrite,
  F5/F9, and inn-door autosave; guest tries Journal save and F5; both leave, host overwrites solo and reloads, then
  guest rejoins picking the retained character. Takes in: `native-save`, `save-does-not-update-frozen-world`,
  `host-menu-loads-party`.
- **`visit-exit`**: keep (Astra: Check the unsaved solo game returns after leaving and after the host quits. Skip file
  IDs). Today: Guest spawns a local chicken in its solo inn, visits host twice with distinct unsaved solo level/gold,
  gains gold in-session, and exits via /leave then via host quitting to Main Menu. Takes in: `return-guest`.
- **`guest-cannot-save`** (gate today): keep (Astra: Check private refusals, unchanged files and just one autosave
  warning across two doors). Today: Rejoined guest tries console save, F5 quicksave, and two inn-door autosaves; host
  then runs console save. Takes in: `host-journal-save`, `guest-cannot-load`.
- **`host-quicksaves-after-loading-unflagged-save`**: keep (Astra: Quicksaving after loading an unmodded save caused a
  real crash. Verify the save stays with the right character). Today: Host loads a checkpoint save named with
  unmodded flag _0_ (0BADF00D) in a modded game, then presses F5 quicksave. Takes in: `load-lists-only-playthrough`.
- **`save-load-gate`**: keep, matrix suite (Astra: Run all five reloads and follow-up fights with the follower in the
  matrix suite, off the gate, to catch freezes). Today: Guest recruits a follower, then host saves and loads 5 ways
  (quickload, Load menu, named load, party wipe + checkpoint load, inn-door autosave), fighting a wolf for 60 s after
  each.
- **`guest-quicksaves-after-loading-unflagged-save`**: keep (Astra: Returning from a visit restores a different save
  list. Check the guest's original inventory and a safe solo quicksave). Today: Guest saves and loads an unflagged
  (_0_) solo save (0BADF00D) with distinct gold, visits host as kept character, leaves back to solo, then presses F5
  and opens Journal Load.
- **`guest-quits-to-main-menu`** (gate today): keep (Astra: The actual Journal quit and fade must leave the host
  playing and let the guest rejoin). Today: Guest opens Journal > System > Quit > Main Menu and confirms, then
  rejoins the host's session.
- **`join-refused-plugins-differ`**: keep (Astra: Name the extra mod, tell both players why the join failed and let
  the guest join once it matches). Today: Restarts guest with one extra dummy .esp enabled, attempts to join host,
  then restarts guest with matching load order and joins. Takes in: `join-panel-shows-refusal`.
- **`party-panel`** (gate today): keep as the party-list test, simplified, with party-shows-levels: name, Host badge,
  health, dead, level. Today: Damages both players' health to wake the party HUD, checks both party panels,
  hot-reloads both games, and checks again. Takes in: `party-shows-levels`.
- **`guest-joins-elsewhere`**: keep, without the dead chicken: the rejoining guest is brought to the host and does not
  shove it (guest-arrival-leaves-host-in-place). Today: Host spawns and kills a chicken; guest disconnects, coc
  Riverwood to another cell, then rejoins host. Takes in: `guest-arrival-leaves-host-in-place`.
- **`guest-changes-looks-in-session`**: keep (Astra: The host should see both the new face and the vampire change.
  Drop the copy ID check). Today: Joined guest opens showracemenu to change war paint, nose, eyes, hair, and name
  ("Restyled"), then runs player.setrace NordRaceVampire.
- **`cutscene-controls-reach-party`** (gate today): keep (Astra: Check both players get control back at scene end and
  a guest leaving mid-scene gets it back too). Today: Host script calls Game.DisablePlayerControls then
  EnablePlayerControls, then DisablePlayerControls again and guest disconnects mid-cutscene.

### World (27)

- **`guest-craft-raises-story`**: rewrite (Astra: Check a guest craft advances a quest once for both and only the
  guest gets the item. Drop log and copy counts). Today: Guest opens QASmoke's cooking spit with real keys, selects
  the enabled beef recipe, confirms MessageBoxMenu, and cooks beef.
- **`guest-lockpick-menu-builds-lock`** (gate today): keep (Astra: A missing lock made picking impossible. Check it
  appears and the guest unlocks the door for both games). Today: Host locks an inner door at level 25; guest
  activates it with real input (pick_lock), waits for the lock to build, and unlocks it.
- **`shared-wait-guest`** (gate today): keep (Astra: Check both countdowns and calendars across midnight and bring
  over the blessing timers from party-fast-travels). Today: Guest takes 25 health damage, host sets gamehour to
  22:30, and guest initiates a 4-hour wait via the Wait menu across midnight.
- **`guest-journal-keeps-world-running`** (gate today): keep (Astra: The world must keep moving while the guest reads
  the Journal and the host's difficulty must still apply). Today: Guest damages stamina, presses Escape to open
  Journal Menu, and attempts to change difficulty via RPC while it is open. Takes in: `journals-keep-npcs-simulating`.
- **`guest-menus-close-when-target-goes`**: keep (Astra: Check the shop closes and input returns when the merchant
  leaves or dies. Drop the staged chest removal). Today: Guest opens BarterMenu with Belethor while host moves him
  700 units away, repeats while host kills him, then opens ContainerMenu on SMALL_CHEST while host disables it.
- **`host-book-keeps-world-running`**: keep, matrix suite (Astra: Group reading, training, barter, crafting and
  lockpicking in one matrix suite run checking time and stamina). Today: Host opens a placed book (Book Menu),
  Training Menu (on Amren), and BarterMenu (on Belethor), damaging stamina before each. Takes in:
  `host-crafting-keeps-world-running`, `host-lockpicking-keeps-world-running`.
- **`host-map-keeps-world-running`**: keep (Astra: Switch between world and local maps on both games, check the view
  returns and verify offline menus pause again). Today: Outdoors in Riverwood, first host then guest damages stamina,
  opens world map, switches to local map, switches back, and closes; then guest disconnects and opens Journal offline.
- **`party-fast-travels`** (gate today): keep for fast travel only (each player leads one, both arrive, the clocks
  match); the shared wait and the blessing timers move to the sleep and wait tests. Today: Both players cast a timed
  blessing, guest walks and runs a 2-hour shared wait, then both travel to the river and console fasttravel to
  Riverwood twice (host-led, then guest-led).
- **`party-quick-travel`**: keep. Today: In the Sleeping Giant Inn, host's game is stalled while guest exits through
  the load door and immediately re-enters; host is then resumed.
- **`party-uses-door`** (gate today): keep, with guest-quest-teleport as a round (a script moves the guest, the host
  follows); keeps the gate. Today: In the Sleeping Giant Inn, players look apart, host activates the interior load
  door to exit, then guest activates the exterior load door to re-enter. Takes in: `guest-quest-teleport`.
- **`party-stacks-on-arrival`**: keep, with follower-lands-on-guest (Lydia on the guest's spot does not shove it).
  Today: Players look apart and coc to the Sleeping Giant Inn and back to QASmoke; in each cell, guest walks off the
  arrival spot and then walks back into the host. Takes in: `follower-lands-on-guest`.
- **`stale-alias-reference-loads`**: keep, matrix suite (Astra: Reloading a released quest target crashed Skyrim. Keep
  this staged regression in the matrix suite). Today: Host starts CR03, forces an unloaded Embershard Mine reference
  into its alias, demotes/collects it via demote_reference RPC, then forces it into the alias again. Takes in:
  `quest-fill-loads-on-guest`.
- **`host-ahead-npcs-reach-guest`**: keep (Astra: Keep the missing wolf from the outdoor playtest. Check it appears
  when the guest catches up). Today: In Riverwood with god mode, host setposes into unloaded exterior cells ahead,
  guest setposes away and then into the host's grid, and finds a Wolf.
- **`death-stage-runs-once`**: rewrite (Astra: Use the quest's actual Valdr and check his death changes both journals
  once. Drop the three-second script-state check). Today: Host spawns Valdr (defaultSetStageOnDeath), verifies both
  games start in "waiting", and kills him via console.
- **`death-host-npc`**: keep (Astra: This caught a crash after resurrection. Check the revived NPC can draw and attack
  on both games). Today: Host spawns an NPC, equips an iron sword, kills and resurrects it via console, re-equips the
  sword, unrestrains it, and starts combat with the host player.
- **`faendal-letter`**: keep (Astra: Starting A Lovely Letter through Faendal's dialogue checks both journals on a
  real late save). Today: Loads late save in Riverwood; both players walk to Faendal; host talks to Faendal and picks
  dialogue options to start A Lovely Letter (FreeformRiverwood01).
- **`native-quests`**: keep (Astra: Check objectives, completion and radiant targets in both journals during play and
  on join. Drop transfer counters). Today: Host sets BardsCollegeLute stage 15 before guest connects, guest tries
  console setstage 20, host sets stage 20, completes and resets it, then stops/starts/stops radiant quest CR03. Takes
  in: `guest-script-stage-reaches-host`.
- **`player-stage-cutscene-reaches-party`**: keep (Astra: The College scene shows where a private camera effect
  becomes a shared quest cutscene). Today: Host runs player_script_call Game.ShakeCamera (followed by a party fade
  marker), then starts MG04MonkSceneQuest and sets stage 200 via player_script_call Quest.SetCurrentStageID(200).
  Takes in: `player-moment-stays-theirs`.
- **`story-box-host-answers`**: keep (Astra: Both players see the same story choice and the host's one answer closes
  it for both). Today: Host invokes Papyrus Message.Show on a standing stone message, then presses Cancel on the
  host.
- **`marriage-is-the-partys`**: rewrite (Astra: Run the wedding quest and check spouse dialogue for both players. A
  host-only rank check misses that). Today: Host spawns Lydia and calls Papyrus Actor.SetRelationshipRank(guest_copy,
  4) on her.
- **`dragon-soul-reaches-party`**: keep (Astra: Whoever kills the dragon, both players see the absorption and each
  gains exactly one soul). Today: Twice (host as killer, then guest copy as killer), host spawns a dragon, kills it
  via Actor.Kill(killer), and both players move within 400 units of the body.
- **`guest-reads-word-wall`**: keep (Astra: Keep the bug where the guest looks away first. Either player's gaze must
  teach both and enable the draugr). Today: In Bleak Falls Barrow Sanctum, tests guest facing word wall, guest near
  wall looking away then host looking, and host facing wall alone.
- **`map-marker-reaches-everyone`**: keep (Astra: Either player can place or remove the shared pin. Finding teammates
  on the map is a separate rule). Today: Outdoors in Riverwood, guest places a custom map marker, markers are
  cleared, host places one, then guest removes it via P -> "Remove It".
- **`guest-location-change-starts-story`**: keep. Today: Guest runs coc WhiterunBanneredMare to lead the party into
  the Bannered Mare.
- **`guest-pulls-lever-furniture`**: keep (Astra: The dart trial checks damage. This playtest caught the lever itself
  failing to move on both games). Today: In Bleak Falls Barrow, guest activates the pillar lever furniture (0xAA8C3),
  then host activates it.
- **`guest-sleep-fires-host-script`**: rewrite (Astra: Check both eligible players get the rested bonus from a guest's
  sleep and neither gets it from a wait). Today: In the Sleeping Giant Inn with bed owned by player and host rested
  bonuses cleared, guest does a 1-hour control wait, then host sets 22:30 and guest sleeps 4 hours in the bed. Takes
  in: `shared-sleep-host`.
- **`ring-turns-for-client`**: keep (Astra: A guest must be able to turn the claw door through all three symbols and
  see the same position as the host). Today: Both travel to a claw door; guest activates a puzzle ring three times in
  a row. Takes in: `late-join-gets-ring-pose`.

## What is cut (88)

### Combat (21)

- `kill-moves-by-weapon`: 14-case subset of kill-moves-every.
- `death-wipe-host-loads`: odd setup; native-death covers the wipe and the load.
- `kill-move-drops-at-blow`: one case of the matrix.
- `client-spell-kill-credit`: same as client-melee-kill-credit with Firebolt.
- `client-kill-move`: a matrix row: guest on a wolf.
- `friendly-fire-host-firebolt`: a third of friendly-fire-host-lands-once; Astra already removed it.
- `fleeing-is-the-owners`: base Skyrim fleeing; no requirement.
- `quick-sheathe-client-player`: an early test; drawing and sheathing are covered elsewhere, e.g. native-pairs.
- `frozen-wolf-kill-move`: harness-frozen wolf, judged by a log line.
- `revived-guest-gets-up`: respawn is the death-spectate scenario's; its one check that the player gets up with no
  ragdoll body left behind goes there.
- `guest-bump-heard-on-host`: no need seen for it.
- `killmove-odds-every-swing`: mostly tests our /killmove debug command.
- `copy-keeps-spell-after-party-travel`: not logic that matters.
- `copy-flashes-one-shot-effects`: a negative never seen as a bug.
- `guest-swing-moves-host`: the physics matrix covers pushing clutter.
- `cast-client-player`: an early test; casting shown on the host is checked by the merged Flames test.
- `copy-in-combat-foe-left-behind`: asserts the player stays in combat 3 s after a console teleport, though Skyrim
  stops a warped actor's fight (combat E9); looks like it cements a bug.
- `copy-in-owners-combat`: the aggro scenario checks the copy's target.
- `host-kill-move`: (a matrix row: host on a wolf) after its kill-cam clock check moves into kill-moves-every.
- `melee-bash-staggers-hosts-victim`: nothing significant or unique.
- `ability-stays-on-copy`: checks something does not happen.

### Dialogue (17)

- `native-follower-idle`: reads our internal counters.
- `dialogue-nobody-moves`: duplicate of dialogue-witness.
- `dialogue-line-judged-for-guest`: duplicate of dialogue-options-are-the-partys.
- `follower-switches-anchor`: duplicate of native-followers.
- `follower-dog`: duplicate of native-followers.
- `dialogue-host-in-background`: duplicate of dialogue-witness.
- `dialogue-join-by-talking`: dialogue-witness covers joining.
- `dialogue-refused-start`: no need seen for it.
- `dialogue-quest-option-from-host`: a console-made state Skyrim never makes.
- `dialogue-double-click-says-once`: dialogue-competing-picks-recover covers a line said once.
- `placed-speaker-deleted-mid-conversation`: a console-made state.
- `native-gift-interrupt`: dialogue-npc-starts covers a forced conversation closing what is open.
- `follower-anchor-saved`: actor loading, covered elsewhere.
- `follower-hireling`: no need seen for it.
- `follower-placed-anchor-saved`: actor loading, covered elsewhere.
- `npc-clips-match`: overlaps copy-ends-voice-line.
- `dive-client-player`: the swim tests give us nothing.

### Items (13)

- `host-guard-arrest-jail`: the host version of guest-guard-arrest-jail.
- `guest-container-theft-is-stolen`: duplicate of guest-container-theft-and-fine.
- `chest-take-all`: duplicate of native-chest.
- `party-item-bought-back-guest`: alias-item-guest-drops covers it.
- `party-item-moves-guest`: party-buys-house-guest checks both players get the key.
- `party-item-sold-host`: alias-item-guest-drops covers it.
- `party-quest-item-host`: the guest's way is enough.
- `income-shared-spend-own`: console edits, asserts the opposite of the-partys R5; journey-dungeon-trip, native-barter
  and quest-gold-turn-in-guest cover gold.
- `guest-murder-party-alarm`: fires the engine's murder alarm by script, no murder; not a case Skyrim makes.
- `guest-trespass-state`: reads an internal flag after console ownership changes; nothing a player sees.
- `quest-skill-input-reaches-party`: quest-gold-turn-in-guest covers skills.
- `alias-key-taken-guest`: alias-item-guest-drops covers it.
- `party-item-moves-host`: party-buys-house-guest checks both players get the key.

### Movement (11)

- `teleport-keeps-copies`: waits on a log line, compares internal ids.
- `mounted-guest-leaves`: asserts an internal field; GameTests "[mounts]" covers a rider's lost connection.
- `copy-answers-its-ai-procedure`: a debug console command; UnitTests "[CopyPackage]" cover how the package is made.
- `guest-leaves-crafting-mid-craft`: written for a report never reproduced.
- `native-story`: guest-location-change-starts-story covers it.
- `party-travel-with-menu`: dropped by the user.
- `guest-bump-moves-host`: the matrix covers walking into clutter.
- `copy-holds-owners-factions`: console state read back; fast tests cover sending it.
- `copy-runs-owners-package`: console state read back; fast tests cover sending it.
- `held-copy-goes-with-owner`: a console-made state.
- `copy-leaves-water-with-owner`: the swim tests give us nothing.

### Physics (10)

- `guest-push-like-vanilla`: duplicate; the matrix covers it.
- `host-drags-into-npc`: duplicate of the holds-into-npc scenario.
- `host-push-like-vanilla`: duplicate; the matrix covers it.
- `hands-survive-reload-host-player`: tests the DLL swap; GameTests cover raised hands for a later arrival.
- `native-unequip`: never checks what the host sees.
- `guest-bucket-on-npc-head`: no gate.
- `guest-bucket-trick`: the held-bucket test is enough.
- `host-bucket-on-npc-head`: the held-bucket test is enough.
- `host-bucket-trick`: the held-bucket test is enough.
- `guest-chest-lid-after-disable`: a real bug, but it takes a script hiding a chest the player has open.

### Session (9)

- `guest-reuses-world-cache`: Astra: Transfer sizes and performance reports say nothing about what the returning guest
  finds.
- `stack-walk-stops-at-stub`: Astra: This checks the crash reporter through a harness command.
- `steam-join-sends-save-fast`: Astra: The invite tests cover joining. The four-second transfer target is a benchmark.
- `guest-makes-character-then-joins`: Astra: The invite covers the same creation and return. The first-session journey
  covers direct joining.
- `host-quickloads-party`: Astra: The guest's personal state test already runs this exact quickload and checks more.
- `race-menu-tab-after-race-change`: Astra: The skipped tab came from test clicks. The creation tests already use the
  race menu.
- `solo-save`: Astra: No session starts here. Keep solo Continue coverage outside the duo.
- `late-join-gets-quests`: Astra: The quiet join in native-quests already checks an earlier lute stage arrives without
  replaying it.
- `native-images`: made-up screen effects during a join, no bug behind it.

### World (7)

- `form-state-round-trips`: Astra: This round-trips raw save bytes through the harness. The lock and character tests
  check what players see.
- `natives-reach-matches-ida`: Astra: Comparing our script classification table with IDA is an engineering check.
- `load-door-not-replayed`: duplicate of party-uses-door.
- `quest-roles-match-host`: Astra: The CR03 round in native-quests already checks the host's choice of quest roles.
- `quest-stage-reaches-guest`: Astra: The dungeon journey already checks these exact lute stages and objective.
  Native-quests also checks completion.
- `guest-spawns-no-critters`: Astra: Each game may have its own critters. Matching dragonfly counts contradicts that
  rule.
- `plate-counts-client`: Astra: The dungeon journey already walks the guest over this exact Kolbjorn plate and checks
  it goes down and back up.
