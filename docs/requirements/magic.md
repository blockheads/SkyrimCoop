# Magic

Spells, shouts, powers, staves, scrolls, potions and enchantments: what a cast shows and does on the other games, the
effects an actor carries, whose a summon is, and what of a player's magic is its own or the party's.

## Requirements

Skyrim's own behaviour is the base (README, "The base"); these are only what playing together adds. A hit's damage
counting once is combat's, the hands and the casting animation are actors' and animation's, the ragdoll a shout
causes is physics', a potion as an item is items'.

- **R1. Every game sees what is cast.** Whoever casts it (a player, an NPC, a trap, an object a script casts from)
  and whatever it is: its projectile, beam, area or blast flies from the same place the same way on every game, for
  as long as it is held, and ends on all together. A player who arrives during a held cast sees it; a cast already
  over is not played again.
- **R2. A spell does to any actor what it would in its caster's own game.** Harmful or helpful (a heal on another
  player), it lands once on its target, judged as Skyrim judges it for that caster: its perks, its dual cast, the
  target's resistance. The magicka and the skill experience are the caster's alone.
- **R3. An actor's effects and spells are the same on every game.** Which effects are on it, from whom, and when
  each ends; which spells, shouts and abilities it has. What an effect makes of it (invisible, paralysed, calmed,
  afraid, behind a ward) it is on every game, and a script or a condition asking about it gets one answer.
- **R4. An effect's look shows on every game.** On the actor Skyrim draws it on and for as long as Skyrim shows it:
  held while the effect lasts or flashed once, gone on all at its end, and already there on an actor that appears
  while it lasts.
- **R5. A summon or a raised body is one actor, and its caster's.** One on every game, serving the player who cast
  it: it follows that player, fights that player's enemies, counts against that player's limit alone and goes when
  its spell ends. Also for a player who joins while it lives.
- **R6. What a player takes on is that player's alone.** A potion, a disease, a blessing, a standing stone,
  vampirism, a beast form, a power's or a shout's cooldown: only the character that took it changes, on every game
  (two players at two shrines each get their own blessing). It stays with the character through leaving, coming
  back and the host's loads.
- **R7. The party is the Dragonborn.** A word of power one player learns every player knows, and a word wall
  teaches whoever looks at it. A dragon's soul goes to every player, whoever killed it, and each spends its own.
  Spells and powers the story grants go to every player, also to one who was away. A returning character keeps its
  own souls and the words it unlocked.

Checked by: R1 `GameTests "[magic]"` (the Flames and one-shot flows), `"[magic][join]"`, `"[combat]"` (the storm
bolt), `UnitTests "[TrapRules]"`, `"[casting-safety]"`, `HostAuthorityTests "[Magic]"` (shots), on the duo
`cast-client-player`, `storm-call-bolts-reach-guest`, `flames_hurt_both`; R2 `UnitTests "[EffectRules]"`,
`"[conditions][magic]"`, `GameTests "[magic][stamina]"`, `"[magic][friendly-fire]"`, on the duo
`flames-client-hits-host-npc`, `friendly-fire-host-firebolt`, `fus-ro-dah-guest-hits-host`,
`shout-disintegrates-lying-host`; R3 `UnitTests "[OwnerEffects]"`, `GameTests "[traps][effects]"`,
`"[perks][magic]"`, `HostAuthorityTests "[Magic]"` (active effects, spell removal), on the duo
`ability-stays-on-copy`; R4 `GameTests "[magic]"` (the burning flows), `"[instant-visuals]"`, `"[magic][reanimate]"`,
on the duo `burning-shows-on-copy`, `copy-flashes-one-shot-effects`, `guest-summons-familiar` (its shader); R5
`GameTests "[magic][summon]"`, `"[reanimate]"`, `HostAuthorityTests "[Summons]"`, on the duo
`guest-summons-familiar`, `reanimated-npc-stands-on-copies`, `reanimated-npc-kept-on-rejoin`,
`host-loads-active-summon`; R6 `GameTests "[vampirism]"`, `"[dragonborn]"` (the beast form), `"[records]"`,
`UnitTests "[records][own-state]"`, on the duo `client-beast-form-stays-client`, `host-beast-form-stays-host`,
`vampirism-kept-across-rejoin`, `shrine-blesses-client`, `guest_keeps_own_state_on_reload`; R7
`GameTests "[dragonborn]"`, `"[questions][sight]"`, `"[join][dragonborn]"`, `"[story-spells]"`, on the duo
`guest-reads-word-wall`, `dragon-soul-reaches-party`, `guest-console-teaches-own-word`. Nothing checks a staff, a
scroll, a rune, a cloak or an NPC's shout (R1); a heal or any helpful spell landing on another player in a game,
or whose experience a cast earns (R2); invisibility, paralysis, calm, fear, frenzy or a ward on another game, or
an effect's time left (R3); a thrall, an atronach or a summon in a fight (R5); a potion drunk, a disease caught
from an NPC or a shout's cooldown (R6).

## Engine facts

Each says how it is known: **read** (the function's code in IDA, with the date) or **measured** (seen on the duo).

- **E1. An effect is judged once, where it is added, against the caster it is given.** `MagicTarget::AddTarget`
  34526 runs 34547 and `CheckAddEffect` 34525: the effect's conditions (`EffectSetting::ConditionsPass` 11085, the
  target as subject, the caster as target), the target's resistance, a hostile effect refused on an invulnerable
  target. A spell entry's own conditions are read again while the effect lasts (34092, 34063, 34062). `GetIsID`
  21487 compares the base form. *Read 2026-11-23 (IDA, 1.7.104, `conditions.md`, `actor-values.md`).*
- **E2. A projectile's spell lands through its shooter's magic caster.** `Projectile::GetMagicCaster` 44169 takes
  the shooter's; `ApplySpellOnHit` 44206 with none applies nothing; an area spell reaches the actors around through
  34412, each by 34526. An explosion applies its own base's damage and enchantment, not the spell (43849). *Read
  2026-11-24 (IDA, 1.7.104, `projectiles.md`).*
- **E3. A spell a script casts from an object is that object's shot.** `Spell.RemoteCast` 55748 and `Spell.Cast`
  55747 queue one functor (55744); the projectile's shooter is the object, the blamed actor kept only in the caster
  (34697, 34698). *Read 2026-11-24. Measured (`storm-call-bolts-reach-guest`): each Storm Call bolt is launched in
  the game that runs the effect's script.*
- **E4. A concentration spell is a stream of short projectiles,** each its own launch through 44108: Flames, 117
  in 7 s. *Measured 2026-11-24 (Morvunskar's flame jets).* Each of its ends passes `MagicCaster::InterruptCast`
  34408 (the release, the channel running out in 34400, sheathing in 38821). *Read 2026-11-21.*
- **E5. A game that runs a cast charges the actor it runs it on,** in three places (`ActorMagicCaster::Update`
  34143, `InterruptCastImpl` 34140, `SpellCast` 34144), unless the caster's free-cast flag is set (`CheckCast`
  34145 then checks nothing). *Stated in `actor-ai-and-copies.md` (2026-10-13), not said how. Measured the same
  day: an actor shown casting on a second game spent 1.2 to 2.4 magicka of its own there.*
- **E6. A summon's commander is whoever holds its effect, and the effect is its life.** The summon is commanded by
  the effect's caster (`SetCommandingActor` 39950) and listed on it (`AddCommandedActor` 40056), which past the
  caster's limit (a setting and perk entry 68) dispels the oldest; the effect's finish (34991) kills or deletes the
  summon. *Read 2026-11-21 (IDA, 1.7.104, `summons.md`). Measured the same day: a familiar gone at its spell's
  60 s; one made for another actor followed it and fought its attacker.*
- **E7. A raised body is alive without a resurrection or a death event.** `ReanimateEffect::Start` 34750 restores
  health and starts a get-up; `Character::FinishReanimate` 38820, the only caller of 37490, sets life state 4
  (alive to `IsDead` 37483) only for an actor with a reanimator in its process; the effect's finish (34751) queues
  a kill. *Read 2026-12-03 (IDA, 1.7.104, `reanimate.md`). Measured the same day
  (`reanimated-npc-stands-on-copies`).*
- **E8. An effect's look plays on its visuals' target, not always its holder, and lasts only with FX Persist.**
  It starts in 34094 and stops in 34050; `CommandEffect` (34255, reanimate too) draws on the commanded actor;
  without the effect's FX Persist flag it plays once and ends by itself (34769, 34913). *Read 2026-10-22 and
  2026-12-03 (IDA, `change-events.md`, `reanimate.md`). Measured: a reanimate held by its caster glows on the
  corpse; Gift of Charity's shader ends while its hour runs.*
- **E9. Timed effects and power cooldowns are on the actor, and a load replaces them.** The effect list is the
  process's (38795; `LoadActiveEffectList` 34077 deletes every current effect first); a cast power gets one game
  day's cooldown on `Actor+0x188` (38736), counted down by 38824 and cleared by `Actor::Revert` (38825). *Read
  2026-11-23 (IDA, 1.7.104, `player-save-state.md`).*

Not listed: the two places a hand's spell is kept (38928, 37178: actors', `copy-hand-spells.md`), what turning to
ash does to a player's 3D (37616: death's, `death-disintegrate.md`), an instant cast left unfinished when its
target location is missed (34404, 34435), and which script events an effect raises (34092). The first two belong to
other files; the others constrain how a game is told, not what a player sees.

## For other features

- **items.md:** a potion or poison a player brews is the same one, with the same effects, in whoever's hands or
  chest and after its maker comes back; an enchanted item keeps its enchantment wherever it goes, and enchanting a
  party item improves every player's.
- **items.md:** what a player has learned of ingredients' effects and of enchantments is its own and kept with
  the character.
- **actors.md:** the shout or power an actor has ready is the same on every game, and a hand holds its spell again
  after a trip, a load or a rejoin.
- **death.md:** a player turned to ash by another's spell dies a normal death, its body hidden on every game until
  it stands again and no pile left; healing does not stand a downed player up early; a raised NPC dies again with
  its spell on every game.
- **combat.md:** a bolt a shout's script casts counts as its shouter's hit, on an NPC too.
- **physics.md:** a shout's push knocks its victim down the same way on every game.
- **crime.md:** a player's invisibility counts for what the host's NPCs see and hear of it.
- **world.md:** a spell a statue, a trap or a hazard casts lands on the player in it, once.
- **mounts.md:** a summoned horse is ridden like any other.
- **tools.md:** `/heal` heals every player.

## Open questions

- **Magic that changes the world for its caster** (Slow Time, Clear Skies, Storm Call's weather, a detect spell's
  glow): for the caster's game alone, or for every game? Only Storm Call's bolts are covered.
- **Magic Skyrim never aims at its player:** friendly fire makes a player the target of calm, fear, frenzy,
  paralysis or a soul trap. What does each do to a player, and does another player see an invisible one?
- **A helpful spell on another player:** friendly fire earns nothing (combat R4). Does a heal earn its caster
  Restoration experience, as on a follower?
- **A summon or thrall whose player leaves, dies or travels on:** gone, waiting, or the host's? No source says.
- **Vampirism is each player's and beast blood is the party's;** the cure of either is the story's and reaches
  everyone today. Is a cure each player's own choice?
