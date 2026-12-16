# Caster and effect ownership on Steam 1.7.104

Static reads of the unpacked executable in a6fr. [Journal](../journal/1.7.104/rewrite-magic-effects.tsv).
Addresses below are hexadecimal RVAs. The scenarios at the end still need Skyrim.

## What a player copy contributes

Every native player reports an aura row even with no active effects. It contains the current rank of each
stable perk form and base, permanent and current skill values for actor values 6 through 23. Level travels
on the existing actor condition. Each frame with outgoing landings observes its casters once before sending
the batch. The existing effect scan also covers changes without callbacks. An unchanged row costs no packet.
A held effect change still resends the training data. Measure that traffic before splitting the row.

The receiving game installs the changed parts between frames. A new body, private base, middle process or
entry table needs both parts. A landing checks the binding and can wait up to one second for installation.
A private NPC carries the ranks. The skill writes use its actor value owner (38462–38465).
For ordinary directed checks, read that actor's GetLevel, GetActorValue and HasPerk. Sneak is value 15,
Speech is 17. GetLevel (37334) reaches 14384, where +1DD3B3 tests the level scaling flag at +08 and
+1DD3BD reads level at +10. The copy uses a fixed level. Bribe and intimidate explicitly load the global
player inside 37498–37500, including +68836A, +68852F and +688698. Those checks still need the acting
player substituted in the calculation.

- 34526 calls 34547 at +5D1FB0. In 34053 the caster supplies duration and magnitude entry points 30 and
  29 (+5BAF13 and +5BAF30), then the target supplies 42 and 41 (+5BAF44 and +5BAF72). Skyrim applies
  those changes to the effect's +74 and +78. The sender supplies the original magnitude and power on trust.
- 37698 and 40021 consult the base ranks via 37693 and 14320 (base +138). NPC add/remove slots 37694
  and 37695 return without changing them. Entry point dispatch 23526 uses slots FF and 100 (+38D028,
  +38D13B), then 37701/37702 and 40024/40025. The middle process at AIProcess +08 holds 92 arrays of
  stride 18h at +288. Thus HasPerk and entry point evaluation require different data.
- 40681 reaches 40770. The rank limit is perk +52 (+761844). 23828 reads old and new at +397A4E and
  +397A53, queues both at +397A71 and replaces the old rank. 36982 queues task 95. 36991 calls 23822 at
  +66BA8D. It walks the entries at +60, comparing entry rank +1 to old then new. It removes old via
  slot +58 (+39769C) and adds new via +50 (+3976AF). These slots point to 23807 and 23806 for an entry
  point. One form contributes only its current rank. Separate forms in a rank chain each count.
  Compare [BGSPerk](https://raw.githubusercontent.com/CharmedBaryon/CommonLibSSE-NG/main/include/RE/B/BGSPerk.h)
  and [BGSPerkEntry](https://raw.githubusercontent.com/CharmedBaryon/CommonLibSSE-NG/main/include/RE/B/BGSPerkEntry.h).
- Register all native entry points for that rank, including detection, combat, social and magic checks.
  40022 and 40023 require type 2 and an index below 92. Insertion sorts by priority and rank and can
  duplicate an entry. Removal compares pointers (+728366). The copy withdraws its own entries and frees
  its own rank array before replacing ranks, changing base or life, retiring or leaving. An invalidated
  registration or replaced world cannot authorize touching old pointers. The host discards bad IDs and
  zero ranks. Each receiver also skips missing, deleted, wrong-type and out-of-range perks.
- 37703 calls 40026, which walks the base (+7284C1) and queues 23829's work for all perk kinds. Skip
  that visitor on player copies to avoid repeating ability grants and quest stages. The copy's entry
  list cannot reproduce arbitrary new abilities or other side effects of acquiring a perk.

## Who casts a hit spell

At three direct calls Skyrim has selected a spell for a particular attacker and victim. Each hook checks
the E8 and destination 38766 before installation. A changed site stays with its current owner.

| Attack | Entry and selection | Call to 38766 |
| --- | --- | --- |
| Weapon | 51 at +6D5B0B | 38748 +73h at +6D5B23 |
| Bash | 52 at +6CD7EA | 38627 +517h at +6CD807 |
| Arrow | 51 at +7DE636 | 43710 +312h at +7DE652 |

At each call RCX is the victim, RDX the spell and R8 the attacker. 38766 ignores the trailing arguments.
It tail-calls AddSpell for permanent kinds (+6D6C94), otherwise gets the victim's instant caster
(+6D6CA4) and casts on that same victim (+6D6CBE, +6D6CDE). At 34526 the hitter is already lost.

For a player's hit across games only the attacker's game sends that selection. A replay from a player
copy is suppressed. Combat relays contact and damage without replaying DealDamage or ProcessHit.
The target game requires a matching spell in the trained copy's entries 51 or 52. 23527 uses slots
+08 and +10 (23854 and 23856) to read function +11 and data +18. 23528 dispatches function 10 to 23542.
The latter checks type 5 and takes the spell at data +08 (+38DE98 to +38DEA7).
Compare [the entry](https://raw.githubusercontent.com/CharmedBaryon/CommonLibSSE-NG/main/include/RE/B/BGSEntryPointPerkEntry.h)
and [its spell data](https://raw.githubusercontent.com/CharmedBaryon/CommonLibSSE-NG/main/include/RE/B/BGSEntryPointFunctionDataSpellItem.h).
The original game's selection, timing and condition roll are trusted. This avoids rerolling chance.
Custom selection plugins that return a different spell can be refused.

For an NPC hitting a guest, the guest runs the native hit. A placed NPC keeps its own base or the
matched leveled template. A spawned NPC uses the reported NPC base. Both retain native perk processing.
37177 and 37178 check against the actual player at +671519 and +67184E. In their nonplayer paths,
40027 clears the table (40104 frees it and zeroes +288 at +733F97) before slot 101h calls 37703 at
+67153E or +67186E. FinishLoadGame also calls the slot at +69B2CA. 38595 checks attack state 6
(+6CBA23), with no player identity test. The guest's NPC can therefore select its base perk normally.
There is no second host selection. A host-only runtime perk, an unmatched template, or a hit before
the local perk task finishes can give a different or missing result. The fake tests the routing and
resulting aura. The native selection on a guest NPC still needs a live check.

## Created items and lifetime

38748 supplies the weapon as source for both enchantment (+6D5BEB) and poison (+6D5C33).
The receiver rebuilds ordered StackEffect values with the inventory factories and verifies the selected
index and magic effect. A temporary form number never identifies a remote item. A source equal to the
created spell resolves to the local reconstruction. Unsupported inputs include conditional created
entries, food, a distinct temporary source and arbitrary temporary spells. This path covers effect
application. It does not transport the complete identity of a custom staff or projectile for visuals.

36165/36166 use 36184. Weapon and armor arrays live at manager +08 and +20. A matching recipe
(11004, +6408F0) increments the reference at +640951. A new row starts at one (+64099E).
34049 stores spell and entry at +5BAAB7 and +5BAABB. Only temporary alchemy (form type 46) takes
a separate reference via 36170 at +5BAC00. 34119 releases that alchemy reference via 36171 at
+5BEB53 outside loading. StackBase releases the construction reference on every path.

For enchantments, 36169 decrements the row at +63F480, unregisters the form at +63F492 and calls
its deleting destructor at +63F4AB when the count reaches zero. Release failed and repeat acquisitions
immediately. **One manager reference per successfully used local enchantment stays in the loaded world.**
Keep track of those IDs across reconnects, forgetting them on a load even in solo. Effects on the host
player or an NPC can outlive the departing caster. Even the effect destructor reads the spell type at
+5BEB17 and following. Neither a visual ending nor an empty list on a loaded actor proves that the last
borrower has been destroyed. Releasing on disconnect could leave Skyrim dereferencing a freed spell.
Safe final release needs proof of the last borrower across unload and save.

**Cost to the host.** Each distinct guest enchantment retained this way stays in the host's created-object
list and subsequent saves. Repeated hits and reconnects in the same loaded world reuse the same row.
The space cost scales with distinct recipes and their effects. Each manager row is 16 bytes in memory
plus the form and its effects. On disk 36162 walks the weapon and armor arrays (+63E95A, +63E98A).
36177 writes the form ID, four-byte reference count (+63FFE4) and effect count. Each effect adds a form
ID and 16 bytes of effect data (11005 at +14875F through +1487C9), before save compression.

Loading a save without those recipes leaves them behind. Loading the same save without the guest can
still restore them. 36163 calls 36174 (+63EF1A, +63EF3B), which reads the saved count at +63FABC
and passes it to 36183 at +63FC54. The store at +64083D restores that count to the row. A load clears
our local ID tracking, so reuse after reload can add another reference to that saved count. A solo reload
alone is not evidence of reclamation.

## Scripted sources

19710 finds extra 31h and returns its caster at +10 (+2E8D15, +2E8D98). 34697 sets the blamed actor
handle at caster +50 (+5D8F03). 34698 resolves it at +5D8FBF. The casting reference is at +48
(34710) and the current spell at +28 (34404). 34412 uses the actor or the nonactor caster's actor
slot at +5CBE60 through +5CBE78, including for the area visitor 34461. For a matching live extra,
44108 can preserve launch geometry while naming the blamed actor. Loss of that association before
launch remains a live check. An anonymous guest activator cannot publish as the world.

Weather goes through the script cause and GameInput::CastWeather. 56774 sets via 26241, 56773 queues
force (26243), and 56807 releases via 26244. Capture before deferral belongs at VM dispatch. Do not
cast a guest's shout on the host player. Keep one 29924 condition hook for scripts and magic.

## Live checks

Start with a guest's enchanted blade and brewed poison, a perk-boosted spell and a held channel across
a late join. Check magnitude and duration on the victim. Repeat after a model reload, then leave while
a lasting enchantment is active and save and reload. Check one guest bleed against an NPC and an NPC
with a guaranteed base hit spell striking the guest. Check an unrelated self-cast and a failed roll.
Compare solo Whiterun cost for hot condition, effect and launch callbacks. No timing was measured here.

Use population.spell_landings for sender unsupported, host rejected, and target stale, expired,
refused and applied. For the void 38766 call applied counts dispatch, so verify the actual effect too.
Training counts successful updates. Skipped perk counts include host filtering and local registration.

### Three questions about a held effect

Preserve the owner's list order and the dispelled flag on each shared effect. IsSpellTarget
(34513, visitor 34578) skips dispelled effects and Usage Monitor (0x14B) and keeps looking for
another row from that spell. HasMagicEffect (34517) still sees those rows. The keyword visitor
(34518, 34576) also sees them and returns the first matching row's spell. A source with no
portable spell form can still identify its effect. The adapter continues to exclude personal
screen effects and effect settings without a portable form.

The reads are in [the Steam 1.7.104 journal](../journal/1.7.104/agent-traps-synced.tsv).
The copy and late-join tests exercise a flag change without a change in either form number.

In the 1.7.104 executable 34061 sets ActiveEffect flag 0x40000. A forced dispel can run
34092 with a zero time step immediately. This does not define a wall-clock lifetime for
the list entry. The target's update loop 34527 checks the flag after updating the effect.
If still dispelled, it sets bit 31 at RVA 5D216F and calls 34548 with immediate removal at
5D2307. The latter unlinks the entry before invoking the callbacks at 5D3A5A. If the target
isn't updating, the row can linger. A copy follows observed lists, without expiring rows on
a timer. Visual changes mark a holder dirty. The additional owner scan starts 300 ms after
the last complete pass and visits up to twelve actors per frame. The first successful
observation without that row sends the shorter ordered list or clears the final row.
