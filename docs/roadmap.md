# Roadmap — Project Ascend

A north star for finishing Phase 1 and shaping Phase 2. This is a **living design document**,
not a contract: it records the direction we agreed on and *why*, so no idea gets lost and each
build step stays small. Written 2026-07-25; §5 rewritten 2026-08-06 after the Phase 2b bot
measurement sent the plan somewhere it had not expected to go; §7 (the technical trajectory
to ImGui, persistence and Godot) added 2026-08-18, and §5 reordered the same day when the 2c-3
upper-bound measurement showed the structure had to come before the mechanism; the curve
rebalance was promoted out of §6 and into the phase on 2026-08-20, when Hold and Slay turned out
to have gradients the difficulty curve never lets fire; 2d was restructured on 2026-08-21 around
several teams and sorties that take time, which moved the save system forward and sent the curve
back to last on purpose; 2d-3 shipped on 2026-08-26 and its measurement put an economy pass ahead
of both save and time. Brought up to date on 2026-10-13: 2d-4 and 2d-5 shipped, 2d-6 half built,
how a sortie takes time decided (*2d-6* below), milestones added (§8), and §7's numbers re-measured.
T2 (the ImGui front-end) dropped on 2026-11-21: the product's visuals are Godot (§7).

Read alongside: the [Phase 0 baseline](technical-documentation.md), the
[Phase 1 additions](technical-documentation-phase1.md), the [style guide](style-guide.md), and
the [backlog](backlog.md) (which holds the raw playtest data, evaluation tables, and the parked
ideas this roadmap places into a sequence).

---

## 1. Where we are

- **Phase 0** — baseline: generated units with histories, the tower, permadeath, the Necropolis.
- **Phase 0.5** — scarcity and legibility: essence economy, team cap of 5, the 4-tier danger
  forecast, and the residual incident (safe floors are never *certain*).
- **Phase 1** — loss with continuity: permanent injuries (`injuries.txt`, never healed, real
  stat penalties) and the Training Camp (a bench where units level between incursions; an
  essence sink; trainers pulled from the active team as a real trade-off).

**Phase 1 is essentially feature-complete for its thesis, and validated.** The bot showed the
camp *eliminates the death-spiral collapse* (0 wipes, every death backfilled); a real human
session showed the intended loop — an **injured veteran becomes a trainer** — emerging on its
own, with no prompting. Today's polish pass finished the legibility: injury stat costs are now
visible (`{One-Handed (-3 STR)}` on the roster and card, via a shared `injuryLabel`), trait
deeds vary instead of repeating, and the camp's slot label is unambiguous.

**Phase 2, as of 2026-10-13** -- the floor became a mission and the run became a sortie. Done:
objectives with four real mechanics (Hold, Slay, Retrieve, Rescue), trait fit, recon by unit,
several parties, one floor per sortie, floors with their own difficulty, tiered summoning (2d-4),
a save file (2d-5) and the first half of timed sorties (2d-6, "6a"). The game builds on Windows
(MSVC) and Linux (g++/clang++) from one source since 2026-10-05. Open: the rest of 2d-6, the curve
(2d-7), personalities (2e), and the gate that closes the phase -- which has not flipped.

---

## 2. The diagnosis: is the "wall" a real problem, or just RNG?

Both — but not as it looks. The wall is a real *mathematical ceiling*: `danger = 20 + 15*floor`
climbs relentlessly while team power grows slowly (XP curve + churn from deaths). There is a
floor past which even maximum luck loses. That ceiling exists.

**But the wall is the symptom, not the disease.** Each floor, the only decision is *climb or
retreat*, and the forecast dictates it. There is no in-floor tactics, no composition that
changes the math, no mid-incursion resource management. The player is a **spectator to the RNG
with a stop button**. That is why it "feels like all RNG": not too much chance, but *no lever
that shapes it*.

The data agrees, all pointing the same way (see the [backlog](backlog.md) evaluation table and
the human session log):
- The camp removed collapse but did **not** move the ceiling (~13-15 aggressive, ~17-19 safe;
  trainer level does not raise it).
- The human session was 9 incursions of the identical "climb until red" pattern; the record
  crawled 6 → 10.

**Operative conclusion:** raising the ceiling (rebalancing danger vs. power) does **not** fix
the game — it just moves "say yes until red" from floor 15 to floor 30. The real work is to add
**decisions that let planning and skill move the odds**. The rebalance comes *after*, and
softer, so those decisions have room to breathe.

---

## 3. The organizing principle for Phase 2

Separate two things that are easy to conflate:

1. **The mission framework** — *what* a floor asks and *what* resolves it. Built once.
2. **The agent model** — *who* decides how to solve it. This is a **dial we turn up over time
   without rebuilding the framework**:
   - **player-directed** (the player picks composition, recon, and approach; units execute),
   - then **units decide, player nudges** (soft indications),
   - then **full autonomy** with hints.

**Decision (2026-07-25): start player-directed, grow autonomy once there is a base from which a
unit can actually decide.** This is not a compromise — it is the correct dependency order. A
unit that "knows the mission and chooses how to solve it" has nothing to act on until both the
mission framework and a resolution model exist. Building the AI first would be a brain with no
body. (The unit-autonomy layer is nonetheless *thematically central* — see 2d.)

A second cross-cutting principle: **the tower gains a memory.** Today every floor is stateless.
For outcomes to echo, systems need a shared world-state to read and write. See 2c.

---

## 4. Closing Phase 1 (near-term)

- **Done (2026-07-25):** injury stat cost visible (`injuryLabel`, roster + card); varied trait
  deeds (`deeds` bank in `DAMAGE_TRAIT_EVENTS`); "Free trainer slots" label.
- **Remaining:** refresh the docs (this file + the Phase 1 doc + style guide) with the above;
  commit; optional closing tag / release for the colleague's test.
- **Explicitly NOT in Phase 1 closure** (parked to Phase 2 or the backlog): roster bloat / "make
  the whole bench matter", and camp tuning (the data says trainer level is a low-value dial).

---

## 5. Phase 2 — the plan

The pivot: **the mission replaces the scalar `danger`.** A floor stops being one number to beat
and becomes an **objective** with requirements. (Structurally the same move as `deed` → `deeds`:
a flat value becomes structured, data-driven.) This alone breaks the binary: not "do I climb?"
but "can *this* team solve *this* objective — do I have the composition, do I scout first?"

### 2a — Missions as the floor's core  *(first milestone)*

- An `Objective` representation (type + data), data-driven like `encounters.txt`.
- Start with 3-4 objective types, each rewarding a *different* composition, so composition
  becomes strategy:
  - **Slay** — defeat the enemy → STR + offensive traits.
  - **Hold N** — survive N rounds → CON + defensive traits + team size.
  - **Retrieve / Search** — find something → perception/luck + speed, under time pressure.
  - **Rescue** — free a trapped unit → and on success it **joins the roster** (ties straight
    into the permadeath/roster theme).
- **Reconnaissance**: spend essence to reveal the next floor's objective (later, enemy detail).
  This is what finally makes recon *worth it*.
- Resolution stays **player-directed** (per §3): the player chooses composition, whether to
  scout, and an approach; units execute.

This is the smallest thing that makes decisions matter, and it forces the architectural
decisions (how an `Objective` is represented, where floor data lives) everything else builds on.
Good C++ learning vehicle: an `enum` of types + a resolution switch now; possibly virtual
dispatch (an objective class hierarchy) later.

### 2b — Objective-aware resolution  *(done, 2026-08-06)*

The plan was "different stats per objective type". **Measurement killed that before it was
built:** `Generator` gives every unit `STR == CON` (`8 + race*2` for both) and levelling raises
both by 1, so `STR*2 + CON` and `CON*2 + STR` are *the same number*. Only Reckless (+5 CON) and
injuries split them, worth 3-7 points on a team — invisible against a 30-point forecast tier.

So the differentiation went entirely into **traits**, which is where the roadmap always said the
strategy lived:

- `traitFit(type, traits)` — a 12-trait x 4-type table in `Objective.cpp` (+-8 strong fit, +-4
  mild). Columns are near-zero-sum so no objective type is secretly easier; deliberate
  difficulty differences belong in `makeObjective`, where they are visible.
- `teamFit` sums it over the members and it is **added to the team's power for that floor**,
  with a plain-language disposition line under the briefing (`This team is well suited to it
  (+16).`). The number is always shown: an invisible modifier reads as RNG, which is the disease
  we are treating.
- Combat stays an **abstracted exchange**, deliberately not a turn-based tactical engine.

Verified in play: a team of Stubborn/Boaster/Reckless/Cowardly/Greedy/Alert scores +8 to Slay
and -12 to Hold — the same five people, worth twenty points more at killing than at holding
ground.

### The 2026-08-06 measurement, and what it changed

A bot A/B ran 8 campaigns per arm (5 incursions each, identical policy but for scouting):

| arm | best floor min/median/max | deaths | scouts | decisions changed |
|---|---|---|---|---|
| scout ON | 9 / 10 / 12 | 14 | 60 | 8 |
| scout OFF | 9 / **11** / 13 | 14 | 0 | — |

**Scouting lost.** Not for the obvious reason: of 60 scouts the sharpened read was *better* than
the distant one 12 times and worse only 4, so the information encouraged climbing rather than
retreat. Two real causes:

1. **Wrong currency.** 3 essence x 60 = 180, about 22 per campaign — the same essence that pays
   entry tolls and replacements. Information priced against bodies always loses, at any price.
2. **Nowhere to spend it.** 73% of scouts changed nothing, because **the team is locked before
   the incursion**. The only possible answer to "a Hold you don't fit is next" is to turn back.
   Information can subtract; it can never add.

Both consequences are now adopted as the rest of Phase 2, and they replace the old 2c/2d (see
"Beyond Phase 2" below for where those went).

### 2c — Recon by unit  *(done 2026-08-18; personalities moved to 2e)*

Scouting stops costing essence and starts costing **people**. You send someone ahead; what comes
back depends on who they are. The cost is force (they sit out the floor) and risk (they can come
back hurt, or not at all) — the same currency as everything else in the game, which is the point:
information now carries the GDD §1.1 stakes.

One report, three things it can carry, each losable or corruptible on its own:

```cpp
struct Report {
    std::string scout;    // who went -- every line is attributed to them by name
    bool sawType;         // did they bring the objective back at all
    ObjectiveType type;   // what they claim it is (only meaningful if sawType)
    bool sawDanger;       // did they get close enough to judge the odds
    int bias;             // added to the power they report: >0 tells it rosier than it is
};
```

The design keystone: **one lie, cascading.** If a Superstitious scout claims Rescue when the
floor holds a Hold, the sharpened forecast is computed with the *Rescue* fit and comes out wrong
on its own. No second falsehood to author, no second thing to keep consistent.

Lives in a new `Scouting.h/.cpp` — `Objective.h` deliberately does not know `Unit`, and
`Incursion.cpp` is already 450 lines.

**Decided 2026-08-18: the scout is picked from the TEAM, never from the roster.** Three reasons,
ascending in weight: the bench is back at base and cannot slip ahead to a floor it never climbed;
a roster-wide pick would mean never packing an Alert at all (leave them home, send them to look),
undoing the very work that makes composition matter; and it would **kill the fatigue cost before
it exists** — a scout who was never going to fight costs nothing, so information would be free
again, which is precisely the failure the 2026-08-06 measurement recorded, just in another
currency. The rule: **the roster decides who enters the tower; once inside, you may only spend
what you brought.** The roster-wide instinct is sound but belongs at the door — in 2d's sorties,
where a scouting party is paid for with expedition slots.

| Step | What | Note |
|---|---|---|
| 2c-1 | `Scouting.h/.cpp`, `Report`, `scoutAhead` returning a *perfect* report; wire it in, retire `SCOUT_COST` | **done** -- behaviour-neutral but for the attribution |
| 2c-2 | Voice: reports attributed and framed as claims; the hindsight line when a report was wrong | **done** -- plus the §1.4/§1.5 rewrite, below |
| 2c-3 | Fatigue: optional `excludeId` on `teamPower`/`teamFit`; the scout sits out the floor they scouted | **done, then measured** -- see below |

Personalities and the closing measurement were 2c-4 and 2c-5. They now live in **2e**, behind the
structural work, for the reason the next section records.

**A style-guide amendment this needs.** §1.4 ("No lying output") is narrower than it sounds — it
forbids the game reporting success for an action that failed. A scout's report is not a result,
it is *a claim by a character*. The rule gets rewritten to separate the two: **the narration
never lies about what happened; a character's report is only ever a claim, and is always
attributed by name.** Three things keep an unreliable report readable as personality instead of
as a bug: attribution (never "the scouts", always "Keira"), honest hedging (the *tone* must not
fake confidence the scout does not have, even when the content is wrong), and a hindsight line on
arrival (*"Keira had promised an easy fight."*) so the player blames Keira and not the game.
Omission is the cleaner half and comes first: a scout who never got close simply brings back less.

### The 2c-3 upper-bound measurement, and the reorder it forced  *(2026-08-18)*

Before pouring character into `scoutAhead`, the mechanism was measured **at its ceiling**:
*perfect* information, priced at one unit-floor. Reports can only get worse from there (2e adds
ways to misreport), so a loss here could never be rescued by flavour. 20 campaigns per arm, 5
incursions each, policies identical but for scouting:

| arm | mean best floor | deaths per campaign |
|---|---:|---:|
| scouting ON, perfect information | 9.50 | 1.50 |
| blind (control) | 10.40 | 1.85 |
| | *p = 0.043* | *p = 0.254* |

(permutation test on the difference of means, 200k resamples — no library needed)

**Scouting costs a floor of record and buys no significant safety.** All 88 scouts were then
dissected:

| | count |
|---|---:|
| sharpened read *better* than the distant one | **1** |
| sharpened read *worse* | 58 |
| unchanged | 29 |
| flipped climb → retreat | 30 |
| flipped retreat → climb | **0** |

Two causes, one local and one structural.

**Local: the fatigue cost is triple the signal it buys.** A level-2 unit is ~28 points of team
power, a forecast tier is 30 wide, and `traitFit` swings ±8 to ±20. So excluding the scout from
the sharpened forecast costs a whole tier while the information is worth half of one — the number
the player reads after paying goes *down* almost always, and not because the floor is worse but
because they just weakened the party. **Information arrives permanently disguised as bad news.**
The fix, if it is still needed later: the scout contributes their **stats but not their traits**
(body present, judgement absent), which costs exactly their `traitFit` — the same order as the
signal, and one line: pass `claim.scoutId` to `teamFit` only, never to `teamPower`.

**Structural, and this is the one that matters: 0 of 88.** Not once did information send the team
*up* a floor it would otherwise have refused. With go/no-go as the only decision on the table,
better information can only ever make you more cautious — and caution is precisely what lowers
the record being measured. Three measurements have now said the same sentence three different
ways: **there is nowhere to spend what you learn.**

**Decision (2026-08-18): structure before mechanism.** Personalities and the closing measurement
move out to 2e, behind 2d. Flavour cannot rescue a mechanism whose prerequisite does not exist,
and measuring it again first would only have been a fourth reading of the same wall.

**A methodological correction comes with it.** The bot climbs on green or yellow and retreats on
red — a strategy with no composition in it whatsoever. Such an agent can only ever be *hurt* by
information, because retreating is the only thing it knows how to do with it. We have been
measuring a game about composition with a player that has none, and that cannot be fixed until
composition is a decision made **between** sorties, which is 2d. Until then the validation is
playing it and reading whether the choices feel like choices — see the amended Rhythm.

### What the first human session changed  *(2026-08-19)*

Nine incursions with recon-by-unit in place (full record in the [backlog](backlog.md)). Six scouts
sent, **zero team changes in response**. The reasons reorder the rest of the phase, and two of them
were invisible from the code:

- **The player cannot see traits.** `printUnit` is called from one place in the entire game, right
  after summoning. Nothing else ever shows a unit's STR, CON, traits, history or hook —
  `printRoster` shows none of them. Phase 2b's whole trait-fit system therefore rests on an input
  the player has no way to read. **Nothing else in this phase can be judged until this is fixed**,
  because every measurement so far has asked the player to compose a team blind.
- **The missions are text, not mechanism.** `rounds` is generated, printed and never read; a Hold
  does not produce rounds to hold. The four types differ only in which traits they favour. Knowing
  the type cannot matter much while the type barely does anything.
- **One floor of intel is worthless across an eight-floor climb** — you meet every type on the way
  up regardless, so only the team's average matters. Confirmed in play: the player scouted floor 14
  and entered at floor 5.
- **The fit's bad news is too small.** +24 best case against -8 worst, on a 30-point tier. The
  near-zero-sum columns that keep any objective type from being secretly easier also make a
  5-unit team mediocre-at-everything: 8-10 traits drawn from a balanced table sum to the middle.
  **Column balance kills variance.** The answer is smaller expeditions (2d-3), not bigger numbers.

**Revised order for the rest of Phase 2:**

| | What | Why here |
|---|---|---|
| **2d-0** | A unit can be inspected at any time; traits visible in the roster; bulk summoning and less tedious camp/team assignment | tiny, and it unblocks every decision the phase is about |
| **2d-2c** | One floor per sortie | makes the scouted floor decisive instead of one of eight |
| **2d-3** | Expedition chosen from the roster, places as the cost | small squads give the fit real variance |
| **2b'** | Missions generate actions: a Hold resolves in rounds, and each type does something a number cannot | the largest piece, and what makes the types real |
| **2e** | Personalities, then the closing measurement | unchanged |

2b' is the one the player has been asking for since the first day of Phase 2 ("the floors are
flat"), and it is where the play-by-play resolution of §7's T1 starts to pay off: a floor that
resolves in steps has something to narrate, and a sortie that is one floor can afford to narrate it.

### 2d — One floor per sortie: the structure that gives information a use

Adopted 2026-08-18 on the user's proposal, and it is the fix all three measurements have been
pointing at. An incursion stops being a thirty-floor climb and becomes **one floor**: the party
enters, resolves it, and comes out. Progress happens by re-entering at `record+1` — which the
game already supports, and which the [backlog](backlog.md) currently files under
"the heal-retreat-reenter exploit". Phase 2 stops treating it as an exploit and makes it the
intended path.

What it unlocks, in order of weight:

- **Composition becomes answerable.** You learn what the floor holds, and *then* you choose who
  goes. That is the lever `traitFit` has been waiting for since 2b, and the missing half of every
  measurement so far.
- **The expedition is picked from the whole roster**, with the number of places as the real cost.
  This retires 2c's team-only rule, which existed solely because composition was frozen mid-climb:
  the roster still decides who enters the tower, it is only that now every floor is an entry.
  **A scouting party becomes a sortie of its own** — pay the toll, risk the people, and what you
  buy is knowledge. Including, explicitly, sending someone cheap to die for it: a life with a name
  spent on information, which is GDD §1.1 aimed straight at a mechanic.
- **The greed tension survives and improves.** Re-entry is immediate, so "push on now or regroup"
  is still there at every floor; what changes is that regrouping becomes *interesting* instead of
  a formality.

**The linchpin: leaving the tower must stop being a free full heal.** Today it is one
(`roster.healAll()`), and the toll is trivial once essence piles into the thousands. Ship
one-floor sorties before fixing that and the only correct play becomes "one floor, go home, heal
free, return" — the loop will feel hollow, and it will read as the *design* failing when only the
sequencing did.

| Step | What | Note |
|---|---|---|
| 2d-1 | Healing stops being automatic and total: only those who did not climb recover (`healRested`), and later rest becomes a lobby resource decision | the linchpin; makes the bench matter and gives surplus essence a use |
| 2d-2 | One floor per sortie: the run ends after a floor, re-entry at `record+1` is the supported path, tolls and framing tuned for it | mostly reframing what already exists |
| 2d-3 | The expedition is chosen from the roster, places as the cost; scouting parties become sorties of their own | retires the team-only rule, which the structure makes obsolete |
| 2d-4 | The cheap-fatigue fix, if it is still needed by then | may well be moot once scouting is its own sortie |

2d-1 shipped 2026-08-19. **Steps 2d-2 onward were replaced on 2026-08-21** -- see *Several teams,
and time as the budget* below for the table that is actually being built.

### The curve stops being last  *(2026-08-20)*

Phase 2b' gave Hold and Slay real mechanics, each with a gradient of cost. A session immediately
afterwards produced **zero** costly outcomes in 38 floors: twelve flawless Holds, five one-blow
Slays, nineteen of twenty-one single-roll floors walked (full table in the [backlog](backlog.md)).

The cause is the difficulty curve, and it is arithmetic rather than tuning. `danger` climbs 15 a
floor; `luck` spans 30. So the band in which a team can *sometimes* fail is about **two floors
wide**: below it nothing can go wrong, above it nothing lands at all. Two independent measurements
the same day agree -- 16 of 16 lost Slay fights ended with the enemy untouched, because a team that
cannot reach the threshold cannot reach it at all.

**Section 6 parked "curve rebalance" as *last*, and softer, so that decisions would have room to
breathe. That reasoning was right and its conclusion is now inverted: the decisions exist and
cannot be seen, because no floor is ever close.** Widening the band from two floors to six or eight
is not raising the ceiling -- it is **giving the wall a slope**, and it is what would make
everything built this week visible at all.

It is therefore promoted out of §6 and into the phase, ahead of Retrieve and Rescue. Getting it
wrong is cheap to undo (it is one formula) and the whole point is to be able to *watch* the
mechanics that already exist, so it comes before adding more of them.

Still true, and still the reason not to simply raise team power instead: raising the ceiling only
moves "say yes until red" higher. The target is the width of the uncertain band, not the height of
the wall.

### Several teams, and time as the budget  *(decided 2026-08-21)*

The conversation the curve finding sent us to was "how wide should the uncertain band be". It
produced a different and better answer: **change the structure and the band changes shape.**

Under a climb, the band is a distance you travel, and the arithmetic is
`width = luck span / (wall step - team step)`. Measured over twelve simulated incursions the team
gains ~10 power per incursion but only **~0.8 per floor cleared**, against a wall that climbs 15,
so the team term all but vanishes and the band is `30 / 14.2` -- about **two floors**, exactly what
the session showed.

Under one-floor sorties the team does not grow mid-run, so the team term drops out entirely and the
band is `30 / 15` -- still two floors. **But the decision changes kind.** It stops being "can I do
one more floor with a tired party", taken inside, and becomes **"which five do I send to this
floor"**, taken outside with the roster in front of you. And composition moves the roll further
than luck does: `traitFit` over five units spans roughly +/-40 against luck's 30. So the dominant
source of spread stops being noise and becomes something the player chooses. That is widening the
band in the direction we actually wanted.

**Hence the curve waits.** Retuning 15 now would be tuning a number that is about to mean something
else. After the structure lands, the expectation is a modest 15 -> 10, measured rather than assumed.

#### Time is what keeps the band from closing again

With sorties, lower floors become a training ground -- and that is the trap. A player who can farm
floor 5 at no risk will always farm until comfortably above the wall, and the wall is a wall again.
The band only exists if training costs something.

**A sortie taking real time is that cost.** It puts a ceiling on experience per hour, so there
comes a point where climbing before you are comfortable is the correct play. Time here is not
flavour; it is the load-bearing piece that stops the curve from closing behind us.

And **approximate time rather than a fixed timer** is the same trick as the margin-selected
narration: signal extracted from a number we already had. A party back early, or back at twice its
estimate, has already told you something before you read a line of it.

#### Two conditions that ride along

1. **Training must be slower than climbing, not merely safer.** Experience is `floor * 10`, so a
   risk-free floor 5 run by three parties in parallel out-earns a dangerous floor 12. Not
   pre-empting this -- the measurement should say -- but if farming dominates, the lever is
   returns decaying for floors well below your record.
2. **Recovery must be slower than a sortie.** If a sortie is ~6h and a full heal is ~6h, nobody
   ever climbs hurt and `healRested` means nothing. Wounds only weigh if healing is clearly the
   longer of the two. This is the knob that keeps the roster scarce. *Built in 6c-4 (2026-12-20):
   5 HP an hour of game time, and `step_counts` fails if, at parity, the worst wounded of a party
   back takes less than twice the sortie to mend, at the median.*

#### Ordering, which the dependencies decide by themselves

Timed sorties need persistence -- closing the app cannot erase a party in the tower -- so **T3
(save) is pulled forward out of §7's ordering rule**, as the prerequisite of 2d-5 rather than as
polish. And waiting is only tolerable if there is something else to do while you wait, which is
several teams. So:

| Step | What | Note |
|---|---|---|
| 2d-2 | **Several teams**: the roster holds parties, a unit belongs to at most one, the tower takes one party at a time | pure refactor, no new mechanic; the existing loop still runs, so it is measurable on its own -- **done** |
| 2d-3 | **One sortie = one floor**: the run ends when the floor does, re-entry at `record+1` is the supported path, lower floors are re-enterable as training | mostly deletion in `runIncursion`; **this is where the loop changes shape, so this is where we measure** -- **done 2026-08-26** |
| 2d-4 | **Economy for sorties**: what a floor pays and what a body costs, rescaled now that entering is the loop | added 2026-08-26; it distorts every measurement while it stands -- **done**: toll removed 2026-09-02, summoning tiers 2026-09-04 |
| 2d-5 | Save system (was T3) | prerequisite of the next step, not polish -- **done 2026-09-04** (`SaveGame.cpp`) |
| 2d-6 | **Sorties take time**, announced as an estimate rather than a timer; recovery slower than a sortie | the piece that keeps training honest -- **in progress**: "6a" shipped 2026-09-14, the rest decided 2026-10-13 (below) |
| 2d-7 | Curve, re-measured under the new structure | the swing already widened the band; what is left is the slope |

2d-3 replaces the old 2d-2 and, together with 2d-2 above, subsumes the old 2d-3: an expedition
chosen from the roster is what a party *is* once parties are first-class. The old 2d-4
(cheap-fatigue) stays retired.

Worth naming, because it is the point of the whole project: several teams is also what finally
gives GDD 1.1 its stage. Losing your best party hurts because you built it, and the three parties
standing next to it are what make "built" legible.

### 2d-3 shipped, and what the measurement changed  *(2026-08-26)*

Sorties are in. A run is one floor: pick where to go, see the forecast only for floors you have
already stood on, confirm before anything is spent, resolve, come out. Each floor now carries its
own difficulty -- the floor-scaled magnitude plus a swing of up to `FLOOR_SWING` floors either way,
rolled once and remembered in `state.floorObjectives`, so a floor has an identity worth learning.
A scout's report is recalled at the entry screen (mission claimed and danger read), and the danger
they report is off by up to `SCOUT_SPREAD`, halved by Alert and skewed a further `SCOUT_SKEW` by
Boaster or Cowardly -- error with a direction, which the player cannot see.

The measurement (full tables in the [backlog](backlog.md)) says three things:

- **The band opened.** Middle outcomes went from **0 of 38** on 2026-08-20 to **34 of 153**, 22%.
  Hold and Slay's gradients fire. Nothing about them changed; the curve stopped hiding them.
- **Knowledge buys survival, not height.** Ten times fewer deaths, but a lower record, because
  scouting costs actions. And the informed bot uses what it learns to *avoid* the band -- 5% middle
  outcomes against 22%. The Phase 2 gate reads ambiguous on purpose: what would let knowledge buy
  height as well is **time**, which makes a wasted action hurt and gives holding back a price.
- **A run ends of poverty, not of the tower.** A floor yields `N` and costs `N - 1` to enter: +1 a
  sortie at any depth, against 5 to summon. Losses become unrecoverable, and the last third of a
  bad run is a bot with no party and no essence, doing nothing.

**The third one is new work, and it goes before save and time.** The toll and the summoning price
were set for a game entered once every thirty floors. Under sorties, entering is the whole loop,
so what a floor pays and what a body costs have to be scaled for it. It is the same shape of hole
as the free heal 2d-1 closed, and it will distort every later measurement while it stands.

Revised order for the rest of 2d: **economy -> save -> timed sorties -> curve**.

### Retrieve and Rescue as real missions  *(designed 2026-09-02)*

Half the floors in the game are still one roll and three tiers. Hold and Slay work not because they
loop but because each asks a **different question**, and the two remaining types need their own
rather than a third loop with new text.

| | the question |
|---|---|
| **Hold** | they tell you the duration -- *will you last it?* |
| **Slay** | two pools of health -- *will you get there first?* |
| **Retrieve** | the duration is theirs -- *when do they stop?* |
| **Rescue** | the clock is fixed -- *will you arrive in time?* |

**Retrieve: passes, and the party decides how many.** A pass is a round of searching. Each one
either turns the thing up or does not, and every pass that does not raises how much the floor has
noticed them -- which eventually is a wound. Once they have it they can leave with it, or keep
turning the place over: **you have already won the floor, and the question is whether you gamble
what you won.** Extra passes pay extra essence and cost exposure, which is the only variable payout
in the game and the reason the dial means anything.

**The dial is not a number in the menu. It is who you sent.** The Greedy and the Curious want one
more pass; the Cowardly is already at the stairs. The evidence that this is the right reading is a
cell of the trait table written back in July: **Retrieve is the only objective where Cowardly scores
positively (+4)**, and not for perception -- Alert already covers that. A coward scores well at
searching for exactly one reason: they leave before the floor notices. The table has been describing
this mechanic since before we had it.

Rejected on the way: letting the player set a search depth at entry. It turns the entry screen from
a yes/no into two decisions, and it turns greed into a spreadsheet. *"Hollis wants one more pass;
the others are already on the stairs"* is a scene. *"You set the dial to 4"* is not, and GDD 1.1 says
the loss has to belong to somebody.

**Rescue: their clock, your speed.** The captive's countdown is fixed; how fast the party closes on
them is not, and the table says who pushes -- **Loyal +8, Gentle +8** against **Greedy -8,
Spiteful -8**. Failure has two faces no other type has: arrive too late and the captive dies while
you come home whole, or arrive late *and* expensive, having spent people on someone who was already
gone.

The payoff is unique too: **a person**. Freed captives join the roster with their own history and a
hook naming whoever went in for them, feeding the system already in place. Decided 2026-09-02: they
are generated by the CALLER, not inside resolveFloor -- the seam stays clean and the simulation
keeps knowing nothing about a Generator. Later they should be somebody out of the game's own lore
rather than a fresh roll.

So the four types come to pay in three currencies: Hold and Slay pay the floor, Retrieve pays
essence, Rescue pays a person.

**Where this goes at 2e.** The rejected dial comes back in its good form: you give an **order** --
*don't stay past three passes* -- and they may disobey it depending on who they are. That needs
personalities first, because disobedience is only meaningful if the player could have seen it
coming.

**Neither takes input inside `resolveFloor`.** Every decision is either made at entry or made by the
party, so a sortie can still resolve with nobody watching a console -- which is what 2d-6 needs.
(Still true after 2026-10-13; the step structure of 2d-6 is where input would one day go.)

**Not built yet** *(checked 2026-10-13)*: a freed captive does not join the roster. A cleared
Rescue pays the floor like any other and the captive is never generated.

Rule of three, already predicted: `floorRoll` gets extracted when Retrieve arrives.

### Capture: the bridge between Retrieve and Rescue  *(proposed 2026-09-03, not decided)*

Raised by the user while specifying Retrieve's "caught" branch, and it is better than either mission
on its own. A party that stays too long is not killed but **taken**, and the floor keeps them. Going
back for them is a Rescue whose captive **is your own**.

Everything the Rescue mission was going to give you -- a person with a history and a hook -- you
would instead have *earned and lost*. The captive on floor 9 is the level-7 Nerissa you have been
carrying since the third sortie, not a stranger rolled on the spot. And she sits on the roster
screen marked `[held on floor 9]`, unassignable, every time you open it. No notification needed.

It also gives the game a third outcome it does not have: worse than a wound, not as final as death,
and on a clock.

**Most of it is already built, because it is the training camp with the sign flipped.**
`TrainingCamp::tick(roster, injuries, rng)` is exactly the shape: units held outside the active
roster, ticked once per sortie, holding the injury bank, changing over time. One improves them; this
one takes them apart. `applyInjury` already applies a permanent STR/CON penalty that rest never
mends, so *"he came back, but not all of him"* is true mechanically without writing anything new.

Decided by the user on the day it was raised:

- They are **not** held forever. A clock in sorties or in real hours -- which, later.
- **Who is taken** is weighted by health as well as traits. Deliberately a SEPARATE function from
  `pickWeightedVictim`: wounding the healthiest member is perfectly reasonable, capturing them is
  not -- they take whoever cannot run. Same machinery, different question.
- They **can die** while held, on a roll against what is left of them.
- The longer they are held, the more injuries they accumulate. The user's word for it was a torture
  system, and `applyInjury` plus a per-tick roll is most of it.

Open, and worth answering before building:

- The length of the clock, and whether missing it kills them or only ruins them.
- What a rescued unit comes back **as**. A new hook, certainly. A changed trait? Somebody who has
  been up and down twice should not be the same person, and this is the cheapest place in the whole
  design to say so.
- A death in captivity wants its own necropolis cause -- *"died in the dark on floor 9, still
  waiting"* -- which then becomes a hook on somebody summoned later. The tower does not swallow
  them; it keeps them, and afterwards the others read about it.

**The danger to hold on to.** Torture long enough and they come back worth nothing in stats, at
which point the player learns not to go. The answer is NOT to soften it: it is that the reason to go
must never have been the statistics. They come back with their level, their history and a hook
nobody else has. If the player goes anyway knowing they will get a cripple, the game has won. But
that has to be a decision taken with open eyes, not an accident of tuning.

**Sequencing.** The sub-mission *is* Rescue, which does not exist yet, so this cannot come before it:
Retrieve first (caught = the volley), then Rescue with a generated captive, then capture, which turns
"a generated captive" into "one of yours". Designing Retrieve knowing this is coming costs nothing --
being caught is a single place in the code, and one day it stops saying "they take the volley" and
starts saying "some of them are taken".

### Two ways to play, and which of them is the actual problem  *(2026-09-04)*

Tiered summoning shipped, and the prediction attached to it failed: the blind grinder was supposed
to stall on cheap bodies against the floor-6 wall. It did not, for two reasons neither of us had
counted. **A grinder also earns** -- it clears floors while it loses people, so it saves up and buys
the dear tier every few sorties rather than living on dregs. And **survivors level**, so one good
run sets a record that the deaths never take back.

What the tiers did do is make the outcome extreme rather than rare: deaths per run went
`27, 0, 9, 0, 34, 1, 5, 35`.

**The user's reading, and it corrected mine.** Bodies being usable as ammunition is not a fault. How
someone plays will follow their own values: some will spend people without blinking, others will
treat them as people with somewhere to go home to. The game should let both exist and charge each
of them something different -- which is exactly what the numbers show:

| | floors reached | deaths |
|---|---:|---:|
| grinder | 9.2 | 13.9 |
| careful | 7.1 | **0.0** |

**Two floors of depth for fourteen people.** For a player who counts them that is no trade at all;
for one who does not, it is. Both are viable. That is the space, not a failure of it.

**And a warning about the instrument, which is what made me read it wrong.** The blind bot is not a
callous player: it is a program that cannot feel anything. It measures what is mechanically optimal,
never what is emotionally available. A human who has read Nerissa's hook and remembers pulling her
off floor 9 does not play like it even when it would win. Bot results speak about INCENTIVES; they
cannot speak about GDD 1.1, and any conclusion of the form "the bot proves loss does not land" is
the wrong tool reaching for the wrong question.

**What is actually still wrong is the zero.** The careful bot does not lose few people -- it loses
NONE, not one across eight runs. That is not a way of playing, it is a safety valve that always
works, and what makes it work is that **refusing a sortie is free**: forty-one refusals at no cost.
Caution should cost something and should occasionally fail, and that failure is the one that would
land, because it would be somebody you were looking after.

**The target is not to punish the grinder. It is to make the zero impossible.** Which is time
again -- the fourth measurement in a row to point there.

**One thing the game already does and nobody had looked at:** a grinder's necropolis and a carer's
are different documents, thirty-five names against three. And since new summons draw their hooks
from the fallen, the grinder's roster fills with people carrying the echo of thirty-five strangers,
while the other's carries three they remember. The record of which player you were is already being
kept.

### 2d-6 -- how a sortie takes time  *(6a shipped 2026-09-14; the rest decided 2026-10-13; 6c-1 shipped 2026-11-18, 6c-2 2026-11-21; the chronicle built 2026-12-16)*

**What 6a built.** A `Sortie` records the party, the floor, the moment they left and a seed;
`catchUp` runs on every menu redraw and resolves whatever is due; the length is a placeholder
(`2 * MARCH_PER_FLOOR * floor + 60` game minutes) behind `ASCEND_TIME_SCALE`; `partyIsAway` and
`unitIsAway` stop anyone touching a party in the tower; sorties live in the save. A review on
2026-10-05 found and fixed two bugs in it -- disbanding a party shifted the indices sorties point at
(PR #2), and `catchUp` healed parties still in the tower and resolved sorties in vector order
rather than return order (PR #3). The length now lives in one place, `sortieLength`/`dueAt`.

**Two numbers, from two sources** *(2026-10-06)*. What the player is told is an **estimate**,
built only from what they knew when the party left. How long it really takes is the **true
length**, and it comes out of the resolution: a sortie that goes badly can run long. A party back
early, or at twice its estimate, has told you something before you read a line. `describeWait`
therefore shows the estimate, never the truth -- showing the truth would spoil the outcome.

**The resolution advances in steps** *(decided 2026-10-13)*. The resolution already has a clock:
a Hold or Rescue round, a Slay exchange, a Retrieve pass. So instead of resolving the floor in one
go when the party is due, `resolveFloor` becomes **a state plus a step**: the state is what lives
in its locals today (rounds done, failures, the enemy's health, exposure, progress, the last line,
the rng), `stepFloor` plays one step, and `catchUp` plays as many steps as the clock owes each
sortie. The party is back when the resolution ends. Rejected on the way: resolving the whole floor
at departure on copies and committing on return -- it would give the true length up front, but it
fixes the outcome the moment they leave, which closes the door below.

Three consequences worth writing down:

- **The true length needs no formula.** It is the number of steps the floor took.
- **Where the steps are played changed twice.** The first `Sortie.h` said the sortie is replayed on
  copies and committed at the end, while the code played on the real units; 6c-2 rewrote the comment
  to match the code. The debate of 2026-12-16 turned it round on purpose: the base stays playable
  while a party is away, so the steps play on the `Sortie`'s own copy of the party and home learns
  of it all when they are back -- see *What home knows while a party is away*, below. This is not
  the rejected idea above: the outcome still does not exist until the steps are played, step by step.
  What must still hold is that nothing at home reaches in: the party cannot be changed while it is
  away, and rest excludes `awayUnitIds` (`healRested` until 6c-4, `restUntil` since).
- **The save grows** (done in 6c-2). A sortie in progress stores its floor state and its rng
  mid-sequence (`std::mt19937` writes and reads itself with `<<` and `>>`).
- **The state is a common core plus a `std::variant`**, one alternative per mission
  (`HoldState`, `SlayState`, `RetrieveState`, `RescueState`), not one flat struct with every
  field. Chosen 2026-10-13 for the long run: a Hold cannot carry an enemy's health, a wrong-type
  read throws instead of silently reading zero, and when Capture arrives `std::visit` makes the
  compiler point at every place that must handle it. A virtual hierarchy was rejected: `Sortie` is
  copied (`catchUp`, the save), and a `variant` copies like a value.

**Player input between steps is the seam, not the feature.** The long-term vision is a sortie the
player can intervene in while it runs. Phase 2 does not build that -- every decision is still made
at entry or by the party, so a sortie resolves with nobody watching -- but between two steps is
exactly where an intervention would go, and the structure leaves room for it.

| Step | What | Note |
|---|---|---|
| 6c-1 | `resolveFloor` becomes `enterFloor` + a loop over `stepFloor`, **with identical behaviour** | pure refactor; proven with `app/tests/equivalence.sh` (1,080 sorties, output compared character for character against the commit before). The order of rng draws is the trap |
| 6c-2 | `Sortie` carries the floor state and its rng; `advanceSortie` is one public call per step; the save stores a sortie stopped mid-floor | **identical behaviour** (equivalence against `1907bc6`); `app/tests/save_midfloor.cpp` stops a sortie at every point, saves, reloads and compares it with one that never stopped. `catchUp` still resolves a sortie whole when it is due: with no cost per step there is nothing yet to spread over time |
| 6c-3 | Time per step: `catchUp` plays as many steps as the clock owes each sortie, on the sortie kept in `state.sorties`; the estimate, and `describeWait` (`waitLineOf` since 6c-3c) showing it | decided 2026-12-19 (*6c-3 decided*, below): 30 game minutes a step and a fixed march of 30, the same for every mission and floor. Built in three steps, 6c-3a, 6c-3b and 6c-3c. The chronicle it needed is built -- see below |
| 6c-4 | Recovery slower than a sortie | decided 2026-12-20 (*6c-4 decided*, below): rest goes with the game clock, 5 HP an hour of game time at home, from the moment a party is back, never in the tower. Built in steps: **PR 1** the mechanic and save version 5; **PR 2** the texts; PR 3 the scout's read of their own wounds; PR 4 (optional) colour on the health figure. Before it, `healRested` restored **full** health to everyone not in the tower whenever any sortie came back, and with one party a wound never mended |

**The chronicle comes before 6c-3** *(seen 2026-11-18, decided 2026-12-14, built 2026-12-16)*. A step
used to print as it went, which was harmless while a sortie resolved whole on return. Once `catchUp`
plays steps while the party is still away, every line would have come out there and then:
mid-sortie, spoiling the outcome, and split across sessions if the game was closed in between. Of the
two ways out -- T1 proper (§7: the step returns events and something else renders them), or a
chronicle kept in the `Sortie` -- it is the chronicle, in two steps, both with **identical
behaviour** (equivalence against `4d32048`):

1. Everything a step calls writes to a `std::ostream &out` it is handed, never to `std::cout`.
2. `advanceSortie` prints nothing: it adds what happened to `sortie.chronicle`. `returnSortie`, new,
   prints the chronicle and only then raises the record and prints the closing lines, so the record
   cannot rise before the party is back. At the time only the text and the record waited: wounds,
   deaths and essence still landed at each step, until the next section. The save stores the
   chronicle, one `chronicle` line per line of text; older saves load with it empty.
   `app/tests/save_midfloor.cpp` checks that no call prints, that the text only grows, and that each
   sortie gets its own back from the save.

**The chronicle is not kept after the party returns** *(decided 2026-12-14)*. It is printed once and
goes with the `Sortie`. It is text for one reading, not a record: an Archive of past sorties and the
Godot view will both be built from the events of T1, never by reading this string back. Keeping it
would grow the save with a second source for something T1 has to provide anyway.

**What home knows while a party is away** *(decided 2026-12-16 in a team debate, accepted by the
user; built 2026-12-17)*. The base stays fully playable while parties are in the tower: the player can
summon, train, form parties, spend the essence they already have, send scouts and send other parties.
What waits is only what happens up there -- deaths, essence earned, wounds and experience reach home
when the party is back. The price for the player: they cannot spend that essence or replace one of
the fallen until then.

- As the party enters, the `Sortie` copies it (`climbers`). `advanceSortie` takes `Team`, `Roster`
  and `GameState` as `const` and only touches the `Sortie`: wounds, injuries and levels land on the
  copies, the essence waits in `Sortie::essence`.
- A death makes its `DeathRecord` at the fall, with the traits of that moment, and keeps it in
  `Sortie::fallen`. Until the party is back the unit stays on the roster and in every count, so a
  death halfway through a floor opens no free summoning (`main.cpp`'s free places and the
  `Generator`'s hooks are left as they were).
- `returnSortie` applies everything once -- essence, graves in the order they fell, the dead off the
  roster, the survivors as they came down, the record -- and only then tells it. One camp tick per
  sortie back, never per step. *Rest was one per sortie back too, until 6c-4: it is now a function of
  the game clock alone, see* 6c-4 decided.
- The save writes `essence` in `[sortie]`, then a `[climber]` per member alive and a `[fallen]` per
  member dead. The version is not raised: no reader checks it (it was raised to 2 with the end
  marker, 2026-12-18, below). An older save loads as it was if
  none of its sorties had entered its floor; one that had is refused (decided 2026-12-17), as the
  game never wrote one -- `catchUp` always played a copy, off the list.
- With one sortie out, a sortie plays exactly as before (equivalence against `a5849c4`).
  `app/tests/sortie_away.cpp` checks the rule, and `save_midfloor` that no save made with the party up
  there says anything new about home.
- What home shows of them (built 2026-12-18). In the lists -- the roster and the parties -- each
  member of a party in the tower is one line with no figures,
  `[3] Beatrice (2*) [Party 1, in the tower]`, and on the roster the injuries it left with still
  follow it (a missing hand stays missing; those taken up there wait); the unit's sheet is the unit as it left, under
  "In the tower. This is how they left.". The fallen look exactly like the living until the party
  is back, and `printSorties` reads nothing of what has happened up there. Hooks are on the sheet
  only, never in a list of parties, for anyone; View the roster and View the parties share one
  Inspect (`inspectUnits`).
  `app/tests/home_text.cpp` checks it at every step of 200 sorties.
- The return as it is told (built 2026-12-18): everything lands first, then a heading that gives
  nothing away, `=== Sortie 7: Party 2, floor 4 ===`; the chronicle; one line per fallen, in the
  order they fell, `Osric's name is cut into the Necropolis.`; the result, with the record and the
  essence; and those who came back. Nothing is saved or read from the keyboard in between. A
  scout's grave stores 0 and prints no number, a party's says `(sortie N)`, and the empty
  Necropolis says "No name has been written here... yet.", which stays true while the dead wait up
  there. A floor taken with nobody back still brought its essence and the record, as before (the
  debate's question 4, to be looked at again in 6c-3; *since question 4 was built, 2026-12-19, only
  the record*). `app/tests/return_text.cpp` checks it, and
  that `returnSortie` refuses (throws, before anything lands) a sortie that does not carry exactly its
  party. The number is said on setting out, `Party 2 sets out. Sortie 7.`, and in the waiting list,
  `Sortie 7: Party 1 went up to floor 4. Expected back in about 2 hours.`; the late line ("They
  should have been back by now.") waits for 6c-3. With nobody back, the return ends with "No one came
  back to tell it. The tower remembers."; after each return, what the camp has to tell comes under
  `=== Meanwhile, at the training camp ===`, and a quiet camp prints nothing.

Built before 6c-3, from the same debate (2026-12-18): saving at the end of every round of every menu
(#17), and writing the save to a temporary file and renaming it over the old one, with a save that
fails told and the game going on (#18). And what 6c-3 and 6c-4 have to keep: the steps are
played on `state.sorties`; a finished sortie never advances again; many calls to `catchUp` give what
one does; the estimate and a scout's report are stored when the party leaves; the clock wound forward
is handled; rest starts when the party is back, not when the player opens the game. *Reworded by
6c-4:* **rest is a function of the game clock alone -- never of the returns, nor the steps, nor the
calls to `catchUp`, nor when the game is opened.** One camp tick per sortie back stays.

**Also in 6c-3** *(decided by Girquell, 2026-12-18)*:
- **An end marker in the save**, so that `loadGame` refuses a save that stops between two blocks, or
  an empty one, instead of loading it as a game cut short (backlog, "Open defects and gaps"). It
  changes the format: saves from before it carry no marker and must still load. *Built 2026-12-18:*
  the version is raised to 2 -- the first time a reader checks it -- and a version 2 save ends with an
  `[end]` line. The version is what tells a save cut short from one written before the marker: a cut
  keeps the first line and loses the last. The first line has to be the version (every save ever
  written starts with `version 1`), so an empty file refuses too; a version 2 save refuses without
  the marker or with anything but blank lines after it; a version 1 save loads without it and refuses
  with it. The version line is read whole (`version 1` or `version 2`, nothing else); an `[end]` with
  blanks around it is refused as malformed; a UTF-8 byte order mark at the start is skipped, as a
  version 1 save with one always loaded (QA, #21). `app/tests/save_end.cpp` checks it, cutting a
  save at every byte before the marker is whole; equivalence identical against `568e750`, and against
  `2a63743` after merging #20.
- **The tower submenu calls `catchUp`** *(built 2026-12-18)*. It used to run only at the main menu, so
  a party that came back while the player was in the tower submenu was still "already in the tower"
  until they went back to the main menu. Now every round of the tower submenu starts as every round
  of the main menu does, with one shared call, `catchUpAndSave` in `main.cpp`: `catchUp`, which tells
  each return whole (heading, chronicle, graves, result, those who came back, the camp after it), and
  the save right after it. A party due while the player waits at the tower's prompt is told at the
  next round of the tower, as at the main menu. `app/tests/menu_save.cpp` (scenario `tower`) has a
  party fall due while the tower asks for a key, and checks the return is told there, the party is
  home, and the save on disk holds it when the window is closed. The parties and camp submenus do
  not call it.

**6c-3 decided** *(team debate 2026-12-18, answered by Girquell 2026-12-19)*. The team's design for
the time per step is accepted as it stands. It is built in three steps, each a PR of its own: **6c-3a**,
the game clock (`GameState::clock` and `scale`, the real clock injected into `catchUp` and
`launchSortie`), the estimate and the scout's report stored on the `Sortie`, and save version 3, with
identical behaviour except for the clock wound back; **6c-3b**, the calendar -- steps and march of 30
game minutes, `catchUp` in two phases, `returnAt` with the wipe rule, and the estimate from what the
player knew (`knownObjective`); **6c-3c**, only the text -- the line before "Send them in?", the wait,
the late line and "While you were away". The debate's question 4 comes after, in a PR of its own.
What Girquell settled:

- **The wipe rule is A.** The march back grows with the wounded, `30 + 30 * wounded / size` minutes,
  and the news of a party that died arrives at `max(estimate + 30, end of the last step + 60)`. The
  other rule (B: no longer march for the wounded, the news at `max(end + 30, estimate)`) makes late
  mean "alive": in an unscouted Hold a living party plays every round and comes back late, while a
  wipe comes back on the estimate. With A the living and the dead mix.
- **The four points the whole team agreed on are confirmed as they are:** (1) a fixed march of 30
  game minutes each way, instead of 15 per floor; (2) a floor taken with nobody back raises the
  record, but its essence stays up there ("What the floor paid them stays up there, with them.";
  built 2026-12-19, see *Question 4 built*); (3)
  a clock wound forward by hand is accepted, even again and again: the game does not freeze, and a
  return is never undone; (4) the playtest scale is 10, stored in the save. *Revised the same day:
  without `ASCEND_TIME_SCALE` the game runs at 1, normal speed; the playtest's 10 is
  `ASCEND_TIME_SCALE=10`, and only a new game saves the variable (see 6c-3a built).*
- **The model wanted is live command**: watching the incursion as it happens and giving the party
  orders. It is put off until there is visual content to watch. Its two halves are already out of
  Phase 2 -- *Player input while a sortie runs* and *Real-time visualisation*, under *Explicitly NOT
  in Phase 2* -- and this is where it is said that they are the model the game is heading for.
- **So the wipe rule is provisional.** It only makes sense while the player cannot see the tower:
  watched live, holding back the news of a death would be lying to the player. Until then A is used,
  because with B being late would mean "alive". It goes when the player's input during a sortie
  arrives, and taking it out is cheap: it is one function, `returnAt`. The clock, save version 3 and
  the 30-minute steps serve both models.

**6c-3a built** *(2026-12-19)*. Behaviour is identical except for the clock wound back (equivalence
identical against `94f0c8c`, with g++ and with clang++):

- `GameState` keeps its own clock, `clock`, in game seconds, and its `scale`. `advanceClock` moves the
  clock by the real seconds since `lastSeen` times the scale, and only when real time moves forward.
  `catchUp` and `launchSortie` are handed the real clock (`RealClock`: the game passes `nowSeconds`, a
  test its own), and `printSorties` reads `state.clock`. Before, only `catchUp` kept a clock wound back
  from moving time: `launchSortie` and `printSorties` read the computer's as it was, so a party sent
  with the date wound back came back at once. A party leaves at the clock moved on to the moment the
  player says yes.
- The scale is the game's own and lives in the save. A new game starts at `ASCEND_TIME_SCALE` if it
  is set, otherwise at the default, and saves it. The default is one named constant,
  `GameState::NEW_GAME_SCALE`: **1, normal speed** *(Girquell, 2026-12-19)*. The playtest's 10 is
  `ASCEND_TIME_SCALE=10`, and a test that needs 10 sets it or passes it in, never through the default.
  **`ASCEND_TIME_SCALE` is never saved over a game that exists** *(Girquell, 2026-12-19)*: if it is
  set, the clock runs at it for that run only (`GameState::scaleThisRun`, not saved), and the save
  keeps the scale it had, so the next run without the variable goes back to it (`applyTimeScale`).
  The time the game was closed is not part of the run: the clock first catches up to now at the
  game's own scale, and only then does the variable take over *(QA, #24)*. Otherwise a variable left
  set in the shell would bring a party back early, and a return is never undone. A
  variable that is not a whole number from 1 to 1000 stops the game as it starts, and a save with a
  scale outside that range refuses to load. A new scale does not move the sorties already out: what
  is stored is game time (`Sortie::leftAt`, which was `departedAt`), and the scale only says how
  fast it runs from then on.
- `Sortie::estimate`, in game minutes, is stored as they leave. For now it is `sortieMinutes`, and it
  is what the waiting list counts down from; when they are really back still comes from
  `sortieLength`. 6c-3b gives each its own formula.
- The scout's report is copied into the `Sortie` as they leave (`Sortie::report`), and `enterFloor`
  reads it from there: a scout sent up the same floor after them no longer changes what they find.
- Save version 3: `clock` and `scale` at the top; `estimate` in each `[sortie]`, whose `departed` is
  game seconds from now on; and a `[sortiereport]` block after a sortie that left with a scout's word.
  A version 3 save without its clock, its scale or an estimate refuses to load, and so does one with a
  clock or an estimate below 0, or a sortie that left after the clock. So does one without `lastSeen`
  or with it at 0 or below, and one with a sortie without its `departed` (QA, #23): the clock moves by
  the real time since `lastSeen`, so without it every second since 1970 would count as gone by and
  every sortie would be back at once. Versions 1 and 2 load at scale 1, so the game on disk does not
  speed up, with the clock at the last computer time they had seen (`lastSeen`, or a departure after
  it): every sortie is due at the same second as before, and gets `sortieMinutes` as its estimate and
  its floor's `[report]`. They still load without `lastSeen` or with 0: the game wrote saves without
  it before 6a, with no sortie out, and with a sortie out the clock is its departure. One of them with
  any of the new keys or blocks refuses. `app/tests/game_clock.cpp` and `app/tests/sortie_report.cpp` check it;
  `save_roundtrip` and `save_end` are on version 3.
- Left for 6c-3b, as planned: `played` and `result`, refusing a version 1 or 2 save with a sortie
  mid-floor, and the calendar itself.

**6c-3b built** *(2026-12-19)*. The calendar. What happens on a floor is unchanged (equivalence
identical against `83017b5`, with g++ and with clang++: it plays sorties with `resolveSortie`, which
ignores the calendar); when a party is back, and in what order, changes on purpose:

- **Steps.** A sortie keeps `played`, the calls of `advanceSortie` made so far, entering included, and
  `result`, what the last one came to; `advanceSortie` throws `std::logic_error` on a sortie that is
  over. Entering is call 0 and costs nothing, once the march up is over: call `k` is owed at `leftAt +
  MARCH_MINUTES + STEP_MINUTES * k`, both 30 game minutes, whatever the floor or the mission.
- **`catchUp` in two phases.** First every sortie plays every call it owes, on the sortie kept in
  `state.sorties` -- so a save between two steps keeps the floor where it stands. Then every sortie
  that is over and whose `returnAt` has come is brought home (`returnSortie`), in the order of
  `(returnAt, number)`. Nothing at home can reach a party that is out, so playing one sortie's steps
  before another comes home changes nothing up there.
- **`returnAt(sortie)`**, worked out and never stored. Alive: the end of the last step plus the march
  down, `30 + 30 * wounded / size` minutes, where the wounded are the climbers below their maximum
  health and the size is the party as it went up, fallen included. Wiped (rule A, provisional until
  live command, and only here): the news at `max(estimate + 30, end of the last step + 60)`.
- **The estimate** is `estimateMinutes(knownObjective(floor, state))`: `2 * 30 + 30 * typical steps`,
  with Hold and Rescue their rounds, Slay 3, Retrieve 4, and 4 when nothing is known.
  `knownObjective` gives the floor's own objective if it has been climbed, the scout's claim if one
  came back having seen it, and nothing otherwise; it reads neither the party nor the difficulty nor
  the rng, and `launchSortie` asks it before the floor's objective can be rolled. The launch screen
  prints the scout's objective through it; its words are 6c-3c's.
- **`app/tests/step_counts.cpp`** measures it. On its grid (1,440 floors): Hold and Rescue never take
  more than their rounds; Slay averages 3.2 steps (median 3, 90th percentile 5); Retrieve averages
  1.8 (median 1, 90th percentile 4, at most 9), so 4 is generous for it. With rule A, every wipe is
  late; P(dead | late) is 0.10 with the floor known and 0.14 with it unknown, because the living are
  late too -- 49 % and 34 % of them.
- **Save version 4**: `played` and `result` (`ongoing`, `cleared`, `lost`) in each `[sortie]`. A
  version 4 save refuses a sortie without either, with an unknown result, or with a count its floor
  cannot reach: `played` is 0 exactly when there is no floor state, a result other than ongoing comes
  after at least one step, a Hold's or a Rescue's round is `played` (one less if the floor took the
  last of them mid-round), a Retrieve's passes are `played - 1`, and the floor state is the floor's
  own mission. An estimate of 0 refuses from version 3 on: the game never wrote one. An older save
  refuses with either key, and with a sortie already on its floor -- the game never wrote one, since
  `catchUp` played a copy in one go -- and the rest load not entered and going. Their estimate stays
  the one they were told.
- `app/tests/calendar.cpp` checks it: the boundaries of each step, `returnAt` by hand, the order of
  two returns, the same two sorties minute by minute, with a save and a load every seven minutes or
  in one jump of a year, `knownObjective` and the estimate, and save version 4.
- Left for 6c-3c: all the text -- the line before "Send them in?", `waitLineOf`, the late line and
  "While you were away".

**6c-3c built** *(2026-12-19)*. The text, and one number of the estimate. What happens on a floor is
unchanged (equivalence identical against `2d29902`, with g++ and with clang++: `resolveSortie` prints
none of these lines and does not read the estimate, which only the calendar does):

- **Retrieve = 2** in the estimate's table (Girquell, on QA's proposal in #25). At 4, 91 % of the
  living Retrieves came home early, and being late made a wipe 11 times likelier; at 2, 3 times (QA's
  sweep in #25). `step_counts` on its grid, every mission together, now
  gives P(dead | late) 0.09 with the floor known and 0.14 unknown, and P(late | alive) 0.55 and 0.34.
- **Before "Send them in?"**: `They reckon on being back in about 3 hours.` -- the same number that is
  stored as `Sortie::estimate`, in the waiting list's words and in real time at this run's scale.
- **`waitLineOf(estimate, leftAt, now, scale)`**, pure, and what the waiting list prints after
  `Sortie N: <party> went up to floor F.`. It counts the time left in REAL minutes (game seconds left
  divided by the scale, a part of a minute counted whole): 10 or less "any time now", 30 or less
  "within half an hour", 60 or less "within the hour", under 90 "in about an hour", otherwise "in
  about N hours". It takes nothing of the sortie, so it cannot read `played`, `result` or anything
  that happened up there.
- **Late**: once the time gone by is past the estimate, strictly, the line is `They should have been
  back by now.` A party back early carries no line: the punctuality line is in the backlog, to be
  looked at after the playtest.
- **"While you were away, N sorties came to an end."** before the first return, in the first
  `catchUp` of a run (`GameState::caughtUpThisRun`, not saved) that brings two or more home.
- `app/tests/wait_text.cpp` checks it: every band at its edges and at the second, the scale, late at
  the estimate's second and the one after, the launch line, "While you were away" in the first call
  and not in a later one -- and that the waiting list cannot be an oracle: the same sortie as it left,
  entered, mid-floor, over and on its way down, or wiped, with another chronicle, essence, seed or
  report, reads the same at every moment and both scales.
- Left out, as planned: the question 4 PR, and the text for a party wiped whole (Girquell's open
  question).

**Question 4 built** *(2026-12-19)*. A floor taken with nobody back: the record rises, but what the
floor paid them -- its essence, and a Retrieve's extra -- stays up there. `returnSortie` adds
`sortie.essence` to home only if somebody came back to carry it (`sortie.climbers` not empty), and
with nobody back it says so after the result and before the tower's own line:

```
=== Floor taken ===
Tower record: floor 5  |  Essence: 100
What the floor paid them stays up there, with them.
No one came back to tell it. The tower remembers.
```

Only a floor taken pays (the floor's essence when it is cleared, a Retrieve's extra just before), so a
floor lost carries none, and the line is never said there. The rule lives in `returnSortie`, so a sortie
saved after the floor was taken and before the news came home (version 4, `result cleared`) is held to
it once loaded; the save format does not change. Experience goes with the dead too, as it always has:
the fallen leave the roster.
A floor already in the record, taken again with nobody back, is the same case: the record does not
move, the essence stays up there and the line is said (QA, #27). And since a floor pays only in the
call that takes it, a version 4 save with essence on a sortie whose floor is still going, lost or not
yet entered is one no game wrote, and refuses to load (`checkMission`).
`app/tests/taken_by_nobody.cpp` checks the figures on every mission, on a new floor and on one already
climbed (with somebody back the essence still comes home, a floor lost carries none, and the saved
case loads and comes home the same); `app/tests/calendar.cpp` the three refusals; and
`app/tests/return_text.cpp` the line's place. The equivalence run against `10ef560` is DIFFERENT on
purpose, and exactly as written down before it ran: in the 12 cases of its grid taken with nobody
left, the essence on the result line and in the state goes down by what the floor paid, and the new
line follows the result; nothing else moves (g++ and clang++).

**6c-4 decided** *(team debate 2026-12-20, accepted by Girquell the same day)*. The debate found that
rest went with the returns, not with time: `catchUp` healed everyone at home in full each time a sortie
came back, leaving out the party just down, so with one party a wound never mended, and with two it
mended whole the second the other was back. What was decided:

- **Rest goes with the game clock, and is continuous:** everyone at home -- the bench, parties not
  sent, scouts, and the camp, trainers and trainees alike -- mends **5 HP an hour of game time**
  (`REST_MINUTES_PER_HP = 12`, in `Incursion.h`), in absolute HP: damage is absolute, so how long a
  wound takes says how bad it was. Plan B for the playtest is 15 (4 HP an hour). Permanent injuries,
  STR, CON and the maximum never move resting.
- **On one grid for everybody, with no rng:** between game seconds a and b a unit mends `b/720 - a/720`,
  never above its maximum, so resting to b and then to c gives what resting to c gives. One number of
  state, `GameState::rested`: every unit at home has the health it had at that second.
- **From when, and who not:** those who come back rest from `returnAt`, whenever the call that hears of
  it comes; nobody rests on the way up, on the floor or on the way down.
- **`catchUp`:** the clock; phase 1 as it was; then, for each return in the order `(returnAt, number)`,
  rest up to `returnAt` while the sortie is still in `state.sorties` (so its party is left out), then
  `returnSortie` and the camp's tick -- a knock near the maximum does not commute with the cap -- and
  last, always, rest up to the clock. `healRested` is gone.
- **A party leaves with the health the dialogue printed:** `launchSortie` rests nobody and stays `const
  Roster &`; what they lose is the time spent at the door. Sending a party or a scout from the tower
  starts with `catchUpAndSave`, so that is the dialogue and not however long the prompt was open.
- **Save version 5:** `rested` after `clock`. Refused: a version 5 save without it; an older one with it;
  rested below 0, after the clock, or after an event still pending (a call owed, `nextCallAt`, or a
  return, `returnAt`; at it is allowed). An older save gets the nearest event still pending, no later
  than the clock -- never rest the game did not count, and never past an event (QA's correction in the
  debate; the earliest departure would give hours away). Girquell's own game (version 1, a sortie on its
  way up) loads with rested at its clock. In every version a `[unit]` or `[climber]` with hp below 1 or
  above its maxHp is refused: the game never wrote one, and above the maximum the cap of rest would take
  health away without a word.
- **The guard:** at parity, the median time until a returning party's worst wounded is whole, over the
  time the sortie took, has to be 2 or more (`step_counts`, with `mendsAt`). 2.39 at 12 minutes an HP on
  its grid; the debate's three grids gave 2.24 to 2.9.

**6c-4 PR 1 built** *(2026-12-20)*. The mechanic and save version 5; no text changes. What happens on a
floor is unchanged (equivalence IDENTICAL against `6b6c6e6`: `resolveSortie` rests nobody), and so are
`step_counts`' figures. `app/tests/rest.cpp` checks the rule and fails on `6b6c6e6`; `calendar`'s jump
now carries the wounded, the camp's knocks and its levels, and six hours on, with nobody whole yet, one
jump leaves the same roster as minute by minute and as a save and a load every seven minutes;
`save_roundtrip` covers version 5, each refusal and saves of versions 1 to 4 with a sortie out (one of
them Girquell's game, copied by hand); `menu_save` checks rest to the exact HP, and that sending a party
or a scout starts with a catchUp. **Until PR 2 is merged, one line lies:** a knock at the camp says
"takes a hard knock at the drills, but shakes it off" and the unit no longer mends at once. PR 2 goes in
right after, before any playtest.

**6c-4 PR 2 built** *(2026-12-21)*. The texts, on top of PR 1; one verb, *mend*, and the lists do not
change. A unit wounded and at home gets `Wounds: should mend in about 6 hours` on its sheet, on the
line after HP (`mendsAt` from the clock, in the waiting list's words and this run's real minutes);
whole, or in the tower, nothing. Setting out, right before "They reckon on being back ...", one line
names the party's wounded with the slowest's time: "Beatrice and Hazel are still mending. Left to rest,
they would be mended in about 9 hours." -- told, never asked, and the question is the one it was. The
camp's knock is "takes a hard knock at the drills and keeps at it.", which ends PR 1's lie. "They come
back down still carrying their wounds ..." prints only if somebody comes back below their maximum.
`app/tests/mend_text.cpp` checks the four and fails on `4286439`. The equivalence run against `4286439`
is DIFFERENT on purpose, and only in that line: of the 1,691 returns with somebody back, the 459 with
everybody whole lose it, and nothing else moves (g++ and clang++).

### 2e — Personalities, and the closing measurement

Only once there is somewhere to spend information does it matter *how good* the information is.

| Step | What | Note |
|---|---|---|
| 2e-1 | Omission: Cowardly and Greedy come back without the danger read | the honest half -- a scout who never got close simply brings back less |
| 2e-2 | Distortion: the Boaster's `bias`, the Superstitious scout's wrong `type` | the consequence is already built and verified |
| 2e-3 | Scouting risk: wounds and deaths for whoever goes ahead | Alert and Curious as the reliable end of the scale |
| 2e-4 | The closing measurement | needs a bot that can recompose -- see the gate |

Everything 2e needs is already standing, and was verified on 2026-08-18 with a three-line
temporary lie in `scoutAhead`: a wrong claim cascades correctly through the fit into the forecast,
and the hindsight line names the scout to the player's face. **The punishment was built before the
crime.**

### Where Phase 2 ends

Not a feature checklist — a **falsifiable gate**, the same way Phase 1 closed on bot data:

> **An informed bot beats a blind one.** Same policy, same number of incursions; one scouts and
> recomposes, one does not. Phase 2 closes when the informed arm wins clearly on record floor,
> on deaths, or on both.

As of 2026-08-18 that number is **9.50 against 10.40 mean record floor, p = 0.043 — pointing the
wrong way**, and that is with *perfect* information. It is the honest state of the phase and it is
the number to move. Supporting conditions, all of which the gate implies: a floor asks something
specific (done), composition changes the odds (done), information is obtainable at a price that is
not self-defeating (2c: measured, and found wanting), and there is a lever to answer it with (2d).

**The gate also needs a fairer bot.** The present one climbs on green or yellow and retreats on
red — no composition anywhere in its strategy, so information can only cost it. The closing
measurement needs an agent that chooses *who goes* from the roster in answer to what it learned.
Until that exists the gate cannot be honestly tested, and a failing number says as much about the
bot as about the game.

### Explicitly NOT in Phase 2

Named here because the vision is much larger than the phase, and scope creep is the main risk:

- ~~Real-time expeditions~~ and ~~persistence / save-load~~ -- **pulled into the phase** on
  2026-08-21, when three measurements pointed at time as the missing dimension. They are 2d-5 and
  2d-6 now; the reasons they were once out (no save, a genre change) are recorded in those
  sections.
- **Player input while a sortie runs.** Its seam is built in 2d-6 (between steps); the feature is
  not. Every decision in Phase 2 is made at entry or by the party. It is, with the real-time
  visualisation below, the model the game is heading for (Girquell, 2026-12-19): **live command**,
  watching the incursion as it happens and giving the party orders, put off until there is visual
  content. When it arrives, 6c-3's wipe rule goes (2d-6, *6c-3 decided*).
- Armory, shop, items, equipment. Phase 3 — but note 2d-1 is the seam they plug into.
- Real-time visualisation of a floor resolving. Presentation layer, and it wants the abstracted
  resolution to be settled first. It is what the player would watch under live command (above).
- Unit autonomy, and the tower's persistent memory (both below).

### Beyond Phase 2

The two open-ended layers the old plan called 2c and 2d, unchanged in substance, moved out
because a phase has to end somewhere:

- **The tower has a memory.** Within-run first (floor N affects N+1 via a small `RunState`;
  fled → the floor fortifies; rescued someone → they climb with you), then persistent, where
  *"an important character dies and it has repercussions"* lives. It hangs on the Necropolis and
  the generated histories that Phase 0 already built: Phase 0 gave characters a past, this gives
  their *end* a mark. Material parked for it: the third `Encounter` field (`resolution`) and the
  saved clear-flavor texts in the [backlog](backlog.md).
- **Unit autonomy** — the endpoint of the agent-model dial of §3, and thematically central. It
  **has already begun**: the varied-deeds system is the first atom of "units react to the
  situation", and 2c's unreliable reports are the second — a unit that reports what *it* noticed
  is already deciding something. It grows from there into units stepping up by trait and mission,
  with player indications as soft nudges.

### Rhythm

The loop that worked all through Phase 1 and 2a-2b, kept deliberately:

1. One numbered step at a time, small enough to hold in your head.
2. **The user writes the code.** Guidance names the shape, the trade-off, and what will break.
3. Review, compile, and verify the behaviour *in game* — reading the session log, not assuming.
4. Pre/Post contracts and player-facing text are maintained alongside, and every change reported.
5. Commit at each step boundary.
6. **Bot measurement only when a whole loop exists** — amended 2026-08-18, and the amendment
   matters. Three mechanisms were each measured against a metric the structure could not yet
   serve, and each came back "no": demoralising, and only the third reading told us anything the
   second had not. Between measurements the validation is **playing it and reading whether the
   choices feel like choices**. A negative result is still a result — 2b's A/B is why 2c exists,
   and 2c-3's is why 2d now comes before 2e — but three in a row means the question was wrong,
   not the answer.

---

## 6. Parked ideas, placed in the sequence

From the [backlog](backlog.md), where they fit once the framework exists:

- **Multi-team expeditions + team size cap** → "make the whole roster matter" (composition and
  sacrifice decisions). Pairs naturally with missions (one team holds while another pushes).
- **Trait/skill fusion through experience** → deepens 2b/2d (what a unit lives through changes
  who they are).
- **Camp depth** (infirmary/healing room, training traits like Mentor, prosthetics for injuries)
  → the Phase 1 "deferred" list; turns recovery into a resource decision.
- **Curve rebalance** → **last**, and softer, *after* decisions exist — so it doesn't just move
  the wall.

---

## 7. Technical trajectory: presentation, persistence, engine  *(decided 2026-08-18)*

The design keeps being built where iterating is cheapest — **the console** — and the presentation
layer arrives once the Phase 2 gate flips, not before. A new engine does not move that gate: it
would freeze the design in a state the data says is unproven, and spend weeks rebuilding what
already works to learn nothing about whether the loop is good. **The order below is deliberate.**

### The real blocker (measured 2026-08-18)

| File | Lines | `std::cout` |
|---|---:|---:|
| `main.cpp` | 375 | 85 |
| `Incursion.cpp` | 478 | 56 |
| `Objective.cpp` | 81 | 0 |
| `Generator.cpp` | 84 | 0 |
| `Injury.cpp` | 76 | 0 |

`Objective`, `Generator` and `Injury` port to anything as they stand. `Incursion.cpp` does not,
because there the resolution **is** the printing — one body of code does both. That fusion, not
the absence of an engine, is what blocks every step below.

**Re-measured 2026-10-13 -- the fusion has grown, not shrunk:**

| File | Lines | `std::cout` | on 2026-08-18 |
|---|---:|---:|---|
| `main.cpp` | 570 | 122 | 375 / 85 |
| `Incursion.cpp` | 1054 | 85 | 478 / 56 |
| `SaveGame.cpp` | 469 | 9 | -- |
| `TrainingCamp.cpp` | 218 | 7 | -- |
| `Objective.cpp` | 96 | 1 | 81 / 0 |
| `Generator.cpp` | 85 | 0 | 84 / 0 |
| `Injury.cpp` | 76 | 0 | 76 / 0 |

Every mechanic since August -- four missions, sorties, time -- was written print-as-you-go. Nothing
wrong with that while the design moves, but it is the debt Godot will collect. The cheapest place
to start paying it is 2d-6 (see there).

### T1 — Separate simulation from presentation  *(begins inside 2c)*

Resolution stops printing and starts **returning data**: an ordered list of events that a caller
renders. The console becomes one renderer among later others, and nothing in the rules cares
which one is attached.

It pays off before any engine exists: **the bot could call the simulation directly** instead of
scraping stdout. Most of the 2026-08-06 measurement's cost went into the stdout protocol (the
`"> "` prompt marker; the roster screen printing the team underneath it, whose `[id]` lines carry
no marker and read as free units). With T1 done, running the phase gate drops from an afternoon
to instant and repeatable.

**2c-1 is already the first brick.** `struct Report` is logic that returns data and lets the
caller print it. Build it, watch it work, then decide whether to generalise the pattern across
`Incursion.cpp` — incrementally, one screen at a time, never as one big rewrite.

### T2 — A Dear ImGui front-end  *(dropped 2026-11-21)*

It was there to prove the shape of the UI cheaply while keeping 100% of the code in C++: raylib
for the window, Dear ImGui for the panels. Dropped because the product's visuals are Godot, and an
interim front-end would be a whole interface built to be thrown away. Iterating a UI in GDScript is
as cheap as in ImGui. What T2 had worked out about the order of screens now lives in T4.

### T3 — Save system  *(done 2026-09-04, as 2d-5)*

Pulled forward into the phase because timed sorties could not exist without it. What follows is
the original reasoning, kept for the record. Still owed: sorties in progress with their floor state
(2d-6, 6c-2).

Independent of any engine, and a hard prerequisite for the long-form expeditions in the vision.
The project has **no persistence today**: the only `ofstream` in the codebase is the session log,
and Roster, Team, GameState, Necropolis and the camp all live in `main()` and die with it.

Build it **once**, and only when it is known what has to be saved — which is why it comes after
Phase 2 settles the shape of a run. It must cover the roster and its histories, the Necropolis
(the whole point of the game remembering), essence and the tower record, the camp with its
in-flight training, and eventually expeditions in progress with their clocks.

### T4 — Godot 4  *(the chosen destination)*

**Decided 2026-08-18**, and not a fresh evaluation: it is the engine already intended, already
worked with, and open source — which matters to this project on principle.

It arrives last because by then everything it needs exists: a simulation that speaks in data (T1)
and state that can be written to disk (T3). The simulation stays C++ through **GDExtension**, so
Godot owns presentation, input, scenes and export, and the rules stay in the code they were
learned in. Since T2 was dropped (2026-11-21), T4 follows T1 directly.

**The seam.** What keeps the engine from leaking into the rules:

- **The core stays plain C++.** No Godot `#include` anywhere in it; it builds as the console game
  as it does today, so the tests, `equivalence.sh` and the bot keep working without the engine.
- **One bridge class** (a `RefCounted`) calls the core and translates its results into
  `Dictionary` and `Array` for GDScript. The core's classes (`Unit`, `Team`...) never become Godot
  objects.
- **Exceptions stop at the bridge.** `godot-cpp` builds without them by default, and one that
  reaches the engine takes it down.
- **The save goes through `user://`**, not a path relative to the executable.
- **All visuals are GDScript:** scenes, UI, animation, sound. No presentation code in C++.

**Sequence.** T1 must be far enough along that at least one screen is fed by data instead of
`cout`. Start with the roster (pure display, no input), then the team screen, then the incursion
view. The console front-end keeps working the whole time: two renderers over one simulation is
the point of T1, and the console one is what the bot and the session logs use.

Ruled out on the way: **Unreal** (C++ native but wildly oversized for a management game — you
fight the engine) and **Unity** (C#, which would mean abandoning both the codebase and the
language being learned).

### Ordering rule

Neither T3 nor T4 begins before **the Phase 2 gate flips** (an informed bot beating a blind
one, §5). T1 is the exception and starts now, because it is the only one that makes the current
design work *faster* rather than prettier. T3 became the second exception on 2026-08-21, for the
reason given there. Re-read on 2026-10-13 and kept: the question of *when Godot* has the same
answer it had in August -- after the gate, with T1 far enough along that the simulation speaks data.

## 8. Immediate next step, and the milestones  *(rewritten 2026-10-13)*

**Next: the rest of 2d-6, 6c-3 and then 6c-4** -- 6c-1 (the floor resolves in steps), 6c-2 (the floor
state rides on the `Sortie` and in the save) and the chronicle (a step no longer prints; see the 2d-6
section) are built with behaviour identical, proven against recorded output for fixed seeds. The
debate on what the base knows while a party is away was held on 2026-12-16, and its state is built:
the party plays on the sortie's copy and home learns of it on return (2d-6). The texts that go with it
come before 6c-3. 2d-4 and 2d-5, which this section used to point at, both shipped on 2026-09-04.

**Milestones** *(decided 2026-10-13)*. Showing the game does not wait for Godot, and does not wait
for the gate either -- the gate has no date, and it opens onto the engine move, so a demo tied to
it would be a snapshot of something about to be left behind.

| Milestone | When | What it is for |
|---|---|---|
| **Playtest** | 2d-6 closed | people who know it is a test, playing with time running. It answers what no bot can: **does the curve feel like a wall?** |
| **Demo** | 2d closed (after 2d-7) | something to show: the whole loop with time, a save and a tuned curve |
| **Demo 1, then Godot** | 2e closed and the gate flipped | personalities, the closing measurement, and the start of T4 |

**2d-7 uses two sources.** The **bench** gives the slope -- thousands of samples per cell; a handful
of human players cannot, at ~10 points of noise per 25 floors (see the backlog). The **playtest
logs** say how the slope feels. Neither replaces the other.

**The playtest needs three things first**, all small:

1. `SessionLog` records what the player types, not only what the game prints -- otherwise a log
   from someone else says what happened to them but never what they chose (backlog).
2. A playtest value for `ASCEND_TIME_SCALE`, so a week of evenings reaches the curve. *Decided
   2026-12-19: 10, as `ASCEND_TIME_SCALE=10`; without it the game runs at 1. The variable overrides
   a game that exists for that run only, and is saved only by a new game. Built in 6c-3a.*
3. A way to collect `sessions/*.log` from the players.

**And two housekeeping items that should not wait for any milestone:**

- **`main` is still the 2025 Godot prototype**, and it is the branch GitHub shows. Either merge
  `phase2` into `main` or make `phase2` the default branch.
- **The bot and `bench.py` are not in this repository.** 2d-7 and the gate both depend on them;
  they should be versioned before either is run again.

Deliberately *not* next, and this needed saying out loud on 2026-09-03: **more balance tuning.**
The bench (`bench.py`, described in the [backlog](backlog.md)) makes mission balance cheap to
measure, which made it tempting to keep going -- but tuning has no natural stopping point, and
every number set before sorties cost time gets set again afterwards. Two constraints were fixed and
the rest was left alone deliberately: every mission must be beatable, and the harder ones must be
rarer. Their being unequal is content, not error.

