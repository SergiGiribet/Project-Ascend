# Text style guide — Project Ascend · Phase 0

Rules so that all of the game's console output follows the same logic and aesthetics.
A living reference: when a new text doesn't know what to look like, it copies one of the
canonical formats below.

---

## 1. Principles

1. **Narration creates the bond.** Every event that affects a unit is narrated with its
   **name** and, if it has one, a **trait** woven into the sentence. "Unit_03 died (HP 0)"
   is forbidden by the GDD (§4.1).
2. **English in-game, pure ASCII.** No accents, em dashes (—), curly quotes or `★` in any
   `cout`: the Windows console mangles them. The star is `*`, the dash is `-`.
3. **Punctuation belongs to whoever composes the sentence**, never to the data. Bank entries
   carry no trailing period; templates and narrating code own all punctuation (see §5 of the
   technical documentation).
4. **No lying output — about what the game did.** If an action does nothing (nonexistent id,
   empty bank), the text says so; never a success message for an action that failed. Numbers
   shown to the player are the numbers the simulation actually used.
5. **Characters may be wrong; the narration may not.** A scouting report is not a result, it is
   a **claim by a named unit**, and it is allowed to be incomplete or mistaken — that is the
   whole point of *who you send* mattering. Three rules keep an unreliable report readable as
   personality instead of as a bug:
   - **Always attributed.** Never "the scouts"; always "Yorick". The player has to be able to
     blame a person.
   - **A claim is framed as a claim.** `Their read: Hold the line for 3 rounds.` — never
     `Floor 4 holds ...`. The narration faithfully reports that the unit said it; it never
     asserts it as fact on its own authority.
   - **The truth arrives, and it names them.** When the floor turns out otherwise, a line says
     so with the scout's name, so the mistake lands on the character and not on the game.
6. **Numbers about yourself, prose about the unknown.** The game may show the player a figure
   for something they could legitimately know -- their own team's disposition (`+16`), a unit's
   stats, an essence price. It must NOT put a figure on what nobody has seen: the next floor's
   danger is four tiers of prose, and a scout's chance of coming back is their own qualitative
   read, never a percentage. Two reasons. Nobody in the fiction could compute it, so asserting it
   breaks 5. And a stated probability destroys the information an outcome would otherwise carry:
   if the player is told 13%, a scout coming back teaches them nothing they did not already have,
   whereas an unquantified survival tells them what a body of that strength can survive up there.

## 2. Visual elements

| Element | Form | Example |
|---|---|---|
| Section/menu header | `=== Title ===`, with a **blank line before** | `=== The Necropolis (3 fallen) ===` |
| Menu options | 2 spaces + `N. Action` | `  1. Invoke a new unit` |
| Input prompt | `> ` — **printed only by `readChoice()`**, never by hand | `> ` |
| Question with options | `Question? [1] Option  [2] Option` (2 spaces between options) | `Climb to floor 5? [1] Yes  [2] Return` |
| List item | 2-space indent | `  [3] Beatrice (2*) - Lv 1 - ...` |
| Sub-line of an item (hook) | 8 spaces | `        They found Leander's journal...` |
| Event inside a floor | 2 spaces under the `Floor N:` line | `  Hazel reaches level 2!` |
| Unit card | Framed with `----------------------------------------` (40 dashes) | see §3 |
| Field separator within a line | ` \| ` or ` - ` (consistent within the same line) | `Lv 2 - HP 85/120 - XP 40` |

**Blank lines**: one before every `===` header and before every unit card. Never two in a row.

## 3. Canonical formats

**Unit line** (roster, team, survivors — always identical):
```
  [<id>] <Name> (<race>*) - Lv <level> - HP <current>/<max> - XP <xp>
```

**Unit card** (`printUnit`, on summoning):
```
----------------------------------------
  <Name> (<race>*)  [ID <id>]
  Level <n>  |  XP <xp>
  HP <hp>/<max>  |  STR <s>  |  CON <c>
  Traits: <trait>, <trait>
  Story:  <backstory>
  Hook:   <hook>              <- only if it has one
----------------------------------------
```

**Tombstone** (Necropolis; a scout goes up without a sortie, so their grave has no number):
```
  <Name>, <Trait> and <Trait> - fell on floor <floor> (sortie <n>), <cause>.
  <Name>, <Trait> - fell on floor <floor>, lost scouting the floor alone.
```
With nobody in it: `The Necropolis is empty. No name has been written here... yet.` -- it does not
say that nobody has fallen, which would be false while a party's dead wait up there.

**Incursion chronicle** (the `Floor N:` line presents the ENCOUNTER; everything that happens is
indented below it, in this order: trait event → outcome → essence yield → level-ups →
wound/death; the danger forecast is unindented — it is the narrator speaking about what's
above, not an event of this floor):
```
Floor 4: A drake coils around the stairwell, breathing fire.
  Osric, Brave as ever, holds the line steady.
  The team advances with difficulty.
  The floor yields 4 essence.
  Hazel reaches level 2!
  Beatrice, Reckless as ever, is wounded.
The air grows heavier.
Climb to floor 5? [1] Yes  [2] Return
```

**Danger forecast** (exactly these four lines, one per tier — they are computed from real
odds and must stay truthful; phrased as feelings because trait events can still shift the roll):
```
The way up looks clear.                                <- guaranteed success
The air grows heavier.                                 <- luck decides between ease and wounds
Something waits above, and it is not afraid of you.    <- only max luck survives
Climbing further is death.                             <- mathematically guaranteed defeat
```

**The return** (`returnSortie`: everything lands first, then this, with nothing saved or asked in
between; the heading gives nothing away, each name comes after its story and before the reward, and
the last two lines print only if someone is left alive -- if nobody is, the tower speaks in their
place, and if the floor was taken, a line under the result says why the essence did not move):
```

=== Sortie <n>: <party>, floor <floor> ===

<the chronicle>

<Name>'s name is cut into the Necropolis.     <- one per fallen, in the order they fell, then a blank
<Name>'s name is cut into the Necropolis.

=== Floor taken ===                           <- or === Floor held them ===
Tower record: floor <y>  |  Essence: <e>
They come back down still carrying their wounds. Only rest away from the tower will mend them.
<the party, using the unit line format>
```
With nobody left alive, the last two lines are instead:
```
No one came back to tell it. The tower remembers.
```
And if the floor was taken with nobody left alive, its essence stays up there (Essence is the figure
from before the sortie), and the result says so before the tower speaks:
```
=== Floor taken ===
Tower record: floor <y>  |  Essence: <e>
What the floor paid them stays up there, with them.
No one came back to tell it. The tower remembers.
```

**The camp after a return** (`catchUp`: each return is followed by one tick of the camp; only a
tick that has something to tell is printed, under its heading, and a quiet one prints nothing):
```
<the end of the return>

=== Meanwhile, at the training camp ===
  <Name> reaches level <n> under <Trainer>'s drills.
  <Name> takes a hard knock at the drills, but shakes it off.
  <Name> is maimed in a training accident -- now <injury>.
```

**While you were away** (`catchUp`: only in the first call of a run, and only when it brings two
sorties or more home; it comes before the first return, under a blank line):
```

While you were away, <N> sorties came to an end.

=== Sortie <n>: <party>, floor <floor> ===
```

**Setting out** (`launchSortie`: after what is known of the floor, the party's own reckoning, then
the question; the same time words as the waiting list, from the estimate the sortie keeps):
```
They reckon on being back in about 3 hours.
Send them in? [1] Yes  [2] Hold back
<Party> sets out. Sortie <n>.
```

**The waiting list** (`printSorties`, before every menu; one line per sortie out, under one blank
line; what follows the floor is `waitLineOf`, and it reads only the estimate, the departure, the
clock and the scale -- never what has happened up there):
```

  Sortie <n>: <party> went up to floor <floor>. Expected back <when>.
  Sortie <n>: <party> went up to floor <floor>. They should have been back by now.
```
`<when>` counts REAL minutes left, a part of one counted whole:
```
any time now              <- 10 or less
within half an hour       <- 30 or less
within the hour           <- 60 or less
in about an hour          <- under 90
in about <N> hours        <- 90 or more, N rounded to the nearest hour
```
The late line comes once the estimate has gone by, strictly. Early is never told: a party back early
simply comes back.

**Long text screen** (intro and future narrative screens):
```
=== TITLE ===

Paragraphs separated by one blank line. Lines under 60
characters (narrow consoles). The dash is "--", never an
em dash. Close with a question or a line that lingers.
```

## 4. Narration patterns

- **Woven trait**: `<Name>, <trait> as ever,` for actions/wounds; `<Name>, <trait> to the end,`
  for deaths. The sentence is built piece by piece and the trait piece is only added when the
  unit has one (`if (!skills.empty())`) — never a duplicated sentence in an if/else.
- **Trait event** (DAMAGE_TRAIT_EVENTS in Incursion.cpp): `<Name>, <Trait> as ever, <deed>.` — the
  deed in lowercase, simple present, no subject (`holds the line steady`). The trait name must
  match the traits.txt entry EXACTLY.
- **Death causes** (second field of encounters.txt): lowercase, no period (the tombstone adds
  it), and they must pass the TOMBSTONE TEST: read `fell on floor N, <cause>.` with the dead
  unit as the subject — `burned to ash by the drake` passes; `silenced by a ringing charm`
  (that happens to the monster, not the unit) does NOT. A cause may only be spoken by the
  tombstone and the falling line: putting it in a living unit's mouth is lying.
- **The game's signature phrases** (don't change them lightly — they are identity):
  - `The tower claims them all. No one returns.` (wipe)
  - `The team descends with their spoils and their lives.` (voluntary retreat)
  - `They come back down still carrying their wounds. Only rest away from the tower will mend them.`
    (end of an incursion, only if anyone remains. Replaced `The survivors rest and tend their
    wounds.` on 2026-08-18, when healing stopped being free: the climbers keep their wounds and
    only the bench and the camp recover -- the old line had become a lie under §1.4)
  - `The summoning circle glows...` (summoning)
  - `The tower will be waiting. Goodbye!` (exit)
- **Trait list separator**: `, ` in cards and lists; ` and ` on tombstones (reads more solemn).
  Always with the `first` pattern (separator before every element except the first).

## 5. Color

Colors are ANSI escape sequences (constants in Utils.h; `enableConsoleColors()` activates them
at startup). Three rules:

1. **Color reinforces, never carries.** The text must say everything on its own — session logs
   are colorless (TeeBuf strips ANSI codes from the file) and not every eye tells green from
   red. That's why the in-team highlight also prints a textual `[in team]` tag.
2. **Semantic palette, used sparingly**:
   - `COLOR_GREEN` / `COLOR_YELLOW` / `COLOR_RED` — risk and scarcity (danger forecast tiers).
     `COLOR_RED` also marks **permanent injuries** wherever a unit is listed (a lasting harm,
     shown with its stat cost as `{name (-cost)}` on the roster and an `Injuries:` line on the
     card — both formatted by `injuryLabel`).
   - `COLOR_CYAN` — identity/membership (the essence counter, units in the team `[in team]`).
   - `COLOR_MAGENTA` / `COLOR_BLUE` — training-camp roles on the roster: magenta `[trainer]`,
     blue `[trainee]` (deliberately off the green/yellow/red risk palette).
   - `COLOR_YELLOW` / `COLOR_RED` also paint a unit's **health** when it is not whole: yellow down to
     half of its maximum, that half included, red below it; whole, no color (6c-4). Only `HP x/y` is
     painted (`healthFigure`), and the number stays. It says how the unit is, not what a floor or a
     scouting would do to it. **Never for a unit in the tower**: home does not know how it is, and
     its card shows the health it left with, unpainted.
   - Nothing else is colored. A new color needs a new *meaning*, not a new decoration.
3. **Reset discipline**: every color opens right before the text it paints and closes with
   `COLOR_RESET` right after the last painted character, before the `std::endl`. An unclosed
   color tints the whole console. A color inside a line that already has one (the health on a roster
   line with a role) closes with the line's color instead, and the line closes with `COLOR_RESET`.

## 6. Rules for new texts

1. Pick the closest canonical format (§3) and copy it exactly.
2. If it is an event about a unit: always the name, the trait when it has one (§4 pattern).
3. If it is a menu or question: `===` header or `[1]/[2]` question, and input is read by
   `readChoice()`.
4. Pure ASCII, English, no trailing period in data, full punctuation in narrated sentences.
5. Compile with `/W4` and look at the real output before calling it done: missing spaces
   ("Keirareaches") only show up at runtime.
