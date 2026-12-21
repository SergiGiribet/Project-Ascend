#ifndef INCURSION_H
#define INCURSION_H

#include <random>
#include <string>
#include <vector>
#include <optional>

#include "Roster.h"
#include "Team.h"
#include "GameState.h"
#include "Injury.h"
#include "Barracks.h"
#include "TrainingCamp.h"
#include "Postings.h"
#include "Sortie.h"
#include "Utils.h"

struct Encounter
{
    std::string description; // what awaits on the floor (no trailing period; the chronicle composes the sentence)
    std::string cause;       // matching death cause (lowercase, no trailing period; the tombstone composes it)
};

std::vector<Encounter> loadEncounters(const std::string &path);
// Pre: path points to a text file with one "description|cause" entry per line.
// Post: Returns every entry in file order; throws std::runtime_error if the file is missing,
//       empty, or a non-empty line contains no '|'.

Objective objectiveFor(int floor, GameState &state, std::mt19937 &rng);
// Pre: floor >= 1; rng must be seeded.
// Post: Returns the objective of `floor`. If state.floorObjectives has none for it, rolls one from rng
//       (makeObjective) and stores it there first; otherwise draws nothing. It is the one roll that
//       runScoutMission and launchSortie make for a floor, so calling it first leaves theirs to find it
//       cached, and the rng's sequence is the same. main.cpp calls it before a scout mission, to save
//       the floor before the scout's read of the odds is shown.

void runScoutMission(int scoutId, Postings &postings, Roster &roster, GameState &state, std::mt19937 &rng);
// Pre: rng must be seeded.
// Post: Sends the unit with scoutId up ALONE to look at floor (state.highestFloor + 1), after
//       printing their own read of the odds and asking for confirmation; an id not on the roster
//       is refused and costs nothing, and so is declining. The mission comes from
//       state.floorObjectives, so it is the one that floor will really present. A survivor comes
//       back wounded (SCOUT_WOUND_MIN..MAX) and their claim is stored in state.floorReports for
//       that floor. If the risk roll or the wound kills them they bring nothing back -- the death
//       IS the report -- and they are recorded in state.necropolis (with turn 0: a scout has no
//       sortie of their own, and the grave prints no number), removed from the roster and purged
//       from every party and from the camp (Postings::purgeDead): a scout is picked from the whole
//       roster, so they may belong to any party, to the camp, or to neither.

// The calendar of a sortie (6c-3b), in GAME minutes. The way up and the way down are a fixed march
// each, whatever the floor: the number of steps already carries the floor and the mission, and a
// march that grew with the floor made a safe floor pay as well by the hour as a dangerous one. Every
// step costs the same, whatever the mission: a cost of its own would tell what an unknown floor is.
// Entering is call 0 of advanceSortie and costs nothing.
constexpr int MARCH_MINUTES = 30;
constexpr int STEP_MINUTES = 30;

// Rest (6c-4, Girquell, 2026-12-20): everyone away from the tower mends 1 HP every
// REST_MINUTES_PER_HP game minutes -- 5 HP an hour -- in absolute HP, the same for everyone. Damage is
// absolute, so the time a wound takes to mend says how bad it was. On one grid for all, with no rng:
// between game seconds a and b a unit mends b/P - a/P, P = 60 * REST_MINUTES_PER_HP, so resting to b
// and then to c gives what resting to c gives, whatever the number of calls. The playtest's plan B is
// 15 (4 HP an hour).
constexpr int REST_MINUTES_PER_HP = 12;

long long mendsAt(const Unit &unit, long long rested);
// Pre: `rested` is GameState::rested (or any game second on the grid's terms), and the unit is at
//      home: never ask it of a unit in the tower, which does not rest.
// Post: The game second at which the unit is whole if it rests from `rested` on and nothing else
//       happens to it: (rested / P + (max - health)) * P. A second before it, it is not whole yet;
//       at it, it is. For a unit already whole it is no later than `rested`. Pure: it reads only
//       the unit and the number.

void restUntil(Roster &roster, GameState &state, const Barracks &barracks, long long t);
// Pre: Every sortie in state.sorties names a party that still exists. t >= state.rested (throws
//      std::logic_error otherwise, and nothing changes).
// Post: Every unit at home -- every unit on the roster but awayUnitIds -- mends what the grid gives
//       from state.rested to t (Roster::mend: never above its maximum, and nothing else moves), and
//       state.rested becomes t. A unit in the tower does not: its health is its sortie's until the
//       party is back. Draws nothing from any rng. catchUp is the only caller in the game.

int sortieMinutes(int floor);
// Pre: floor >= 1.
// Post: The 6a formula, in game minutes: 15 minutes a floor each way, plus a flat hour on the floor.
//       Nothing is timed by it any more. It is only the estimate loadGame gives a sortie from a save
//       older than the estimate (version 1 or 2): what that player was told, by the formula they
//       were told it under.

std::optional<Objective> knownObjective(int floor, const GameState &state);
// Pre: None.
// Post: What the player knows the floor's mission to be: its own objective if the floor has been
//       climbed (floor <= state.highestFloor); otherwise what a scout claimed, if one came back having
//       seen it (state.floorReports, sawObjective), right or wrong; otherwise nothing. Reads nothing
//       else -- not the party, not the floor's real difficulty, no rng -- so what it gives away is
//       only what the player has already been told. launchSortie asks it for what to show and what
//       to expect.

int estimateMinutes(const std::optional<Objective> &known);
// Pre: None.
// Post: How long a sortie is expected to take, in game minutes, from what is known of the floor: the
//       march up and down plus STEP_MINUTES for each step it typically takes -- a Hold or a Rescue its
//       rounds, a Slay 3, a Retrieve 2, and 4 when nothing is known. Calibrated by tests/step_counts.

long long nextCallAt(const Sortie &sortie);
// Pre: None.
// Post: When the next call of advanceSortie is owed, in game seconds: entering (call 0) at leftAt +
//       MARCH_MINUTES, and each call after it STEP_MINUTES after the one before. Means nothing once
//       the sortie is over. loadGame reads it to check where rest was counted to.

long long returnAt(const Sortie &sortie);
// Pre: sortie.result is not Ongoing: the floor is over (throws std::logic_error otherwise).
// Post: When the party is back, or the news of them is, in game seconds -- worked out, never stored.
//       The last step ends at leftAt + MARCH_MINUTES + STEP_MINUTES * (played - 1). If anyone is left
//       alive they come down from there: MARCH_MINUTES, plus MARCH_MINUTES times the wounded among
//       them (health below its maximum) over the party's size as it went up, climbers and fallen
//       together. If nobody is, the news comes at the later of the estimate plus 30 minutes and the
//       end of the last step plus an hour (rule A, Girquell, 2026-12-19). Rule A is provisional: it
//       only makes sense while the player cannot watch the tower, and it goes with live command. It
//       lives here and nowhere else so that taking it out is this function.

void advanceClock(GameState &state, long long realNow);
// Pre: None.
// Post: If realNow is later than state.lastSeen, the game clock moves on by the real seconds between
//       them times the scale this run goes at (state.scaleThisRun if it has one, otherwise
//       state.scale), and lastSeen becomes realNow. Otherwise nothing changes: a computer
//       clock wound BACK does not move time at all, so a party cannot be un-returned, or sent "before"
//       one already out, by changing the date. Winding it forward while the game is closed is not
//       preventable and is accepted (Girquell, 2026-12-19): the game does not freeze, and a return is
//       never undone. The scale only says how fast the clock goes from now on: a sortie already out
//       keeps the game time it left at, and the game time that has already gone by stays gone by.

void applyTimeScale(GameState &state, const char *variable, bool returning, const RealClock &realNow);
// Pre: If returning, state is a game loadGame has just loaded, so its scale is between
//      GameState::MIN_SCALE and MAX_SCALE.
// Post: The variable is never saved over a game that exists (Girquell, 2026-12-19). If returning and
//       the variable is set, the clock first moves on to realNow() at the game's own scale -- the
//       time the game was closed is not part of this run, and counting it at the variable's would
//       bring a sortie back early, for good (QA, #24) -- and then state.scaleThisRun becomes the
//       variable, while state.scale, the one the save keeps, does not change. If returning and it is
//       not set, nothing changes. If not returning (a new game), state.scale becomes the variable if
//       it is set, otherwise GameState::NEW_GAME_SCALE, and the save keeps that; the clock is not
//       touched. A bad variable throws std::runtime_error as chooseTimeScale does, and then state,
//       the clock included, does not change.

std::optional<Sortie> launchSortie(int partyIndex, const Team &team, const Roster &roster,
                                   GameState &state, std::mt19937 &rng, const RealClock &realNow);
// Pre: partyIndex must name a party that exists in the Barracks, and `team` must be that party.
// Post: Runs the departure dialogue -- refuses an empty party, asks which floor, shows what is
//       known about it (a forecast if it has been stood on, a scout's account if one was bought,
//       nothing at all otherwise), says how long they reckon they will be -- "They reckon on being
//       back in about 3 hours.", the estimate in real time at this run's scale, in the waiting list's
//       words -- and asks for confirmation. Right before the reckoning, if any of the party is below
//       their maximum, one line names them, in party order, with the time the slowest of them would
//       take to be whole left at home (mendsAt from the clock, in the same words): "Beatrice and Hazel
//       are still mending. Left to rest, they would be mended in about 9 hours." ("<Name> is still
//       mending." for one). Nobody wounded, no line. It is told, never asked: sending them wounded is
//       the player's choice, and the question is the same. Returns the Sortie they left on, or
//       std::nullopt if they did not go -- in which case NOTHING has been spent or changed.
//       `team` and `roster` are const on purpose: deciding to enter cannot hurt anyone, and the
//       compiler is what says so.
//       The sortie gets its number here, the next one in state.incursionCount, and only once the
//       player has said yes: holding back does not use one up. It is said there and then:
//       "<Party> sets out. Sortie N.".
//       If the floor is new its objective is rolled here and cached in state.floorObjectives, so
//       what the player was shown is what they will face. The seed is drawn from `rng` here and
//       never again: from this line on, the sortie owes nothing to anything that happens at home.
//       The sortie does not carry the party yet: advanceSortie copies it as they enter.
//       It stores what the player is to expect, sortie.estimate (estimateMinutes of what
//       knownObjective says before the floor is rolled) -- the number the line before the question
//       was said from -- and a copy of
//       what a scout had said about the floor, sortie.report, if anything (state.floorReports): the
//       party goes up with what was known as they left, whatever is learned at home after.
//       The moment they leave is the game clock's, advanced (advanceClock) to realNow() as the player
//       says yes, and not before: the dialogue can take as long as the player likes.
//       It does not rest anyone (6c-4): the party leaves with the health the dialogue printed, the one
//       it had at state.rested, which it does not move. What they lose is the rest from the last
//       catchUp to the yes, the time spent at the door; main calls catchUpAndSave right before the
//       party is picked, so that is the dialogue and no more. Home rests that time at the next
//       catchUp; the party, in state.sorties from now on, does not.

StepResult advanceSortie(Sortie &sortie, const Team &team, const Roster &roster, const GameState &state,
                         const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries);
// Pre: `team` must be the party named by sortie.partyIndex, sortie.number must be set (the graves
//      carry it), and the floor's objective must already be in
//      state.floorObjectives (throws std::out_of_range otherwise). The sortie carries its party
//      exactly when it is on its floor (sortie.fs), as launchSortie makes it and loadGame lets it
//      through. sortie.result must be Ongoing: a sortie that is over throws std::logic_error, and
//      nothing changes.
// Post: Does ONE thing per call, counts it in sortie.played and keeps what it came to in
//       sortie.result, which it also returns. If the party has not entered yet (sortie.fs is empty) it enters --
//       the copy of the party, the encounter, the trait roll -- and returns Ongoing.
//       Otherwise it plays one step and returns what that step came to.
//       It changes nothing but `sortie`: `team`, `roster` and `state` are const, and the compiler is
//       what says so. The copy is taken from them as the party enters (sortie.climbers, in the
//       party's order), and from then on every step plays on it: wounds and injuries land on the
//       copies, experience and levels are gained by them, the essence paid goes to sortie.essence,
//       and whoever falls leaves the copies for sortie.fallen, with the grave made there and then
//       from the copy as it is at that moment. At home nothing moves until returnSortie: the fallen
//       are still on the roster and in the party, and counted.
//       It prints NOTHING: what happened is added to the end of sortie.chronicle. It does not close
//       the sortie either: after Cleared or Lost, returnSortie brings the party back.
//       Everything carried from one call to the next lives in `sortie`, which is why it takes it
//       by reference -- and it is what the save stores.

void returnSortie(const Sortie &sortie, bool cleared, Team &team, Roster &roster, GameState &state);
// Pre: `team` must be the party named by sortie.partyIndex, and the last advanceSortie on this
//      sortie must have returned Cleared (cleared == true) or Lost (cleared == false). Call it
//      once per sortie: everything it applies, it applies again if called twice. The sortie must
//      carry exactly its party: every member of `team` once, among sortie.climbers and
//      sortie.fallen together, and nobody else. Otherwise it throws std::runtime_error, naming the
//      unit and the sortie, before anything lands -- home is left exactly as it was. That also
//      refuses a sortie that never entered, which carries nobody.
// Post: The party is back, and everything that happened up there reaches home, all of it and only
//       now: sortie.essence is added to state.essence -- unless nobody came back (sortie.climbers is
//       empty), in which case what the floor paid them stays up there and home's essence does not
//       move, though the record still rises; each of sortie.fallen, in the order they fell,
//       is inscribed in the Necropolis and taken off the roster; each of sortie.climbers replaces its
//       unit on the roster as it came down (wounds, injuries, traits, experience, level); the party is
//       purged of its dead; and state.highestFloor rises if the floor was new and taken. Only then
//       is it told, in this order: the heading, "=== Sortie N: <party>, floor F ===", which gives
//       nothing away; sortie.chronicle; "<Name>'s name is cut into the Necropolis." for each of
//       sortie.fallen, in the order they fell; the result, with the record and the essence; if
//       the floor paid them and nobody came back, "What the floor paid them stays up there, with
//       them."; and those who came back, under "They come back down still carrying their wounds. Only
//       rest away from the tower will mend them." if any of them is below their maximum (6c-4: never
//       when nobody is) -- or, if nobody came back, "No one came back to tell it. The tower
//       remembers.". Nothing is printed, saved or read in between.
//       By the Pre the sortie carries its party: advanceSortie copies it as they enter, and the
//       check above holds it to that.
//       The sortie is left as it was; dropping it, and the chronicle with it, is the caller's job.

bool resolveSortie(const Sortie &sortie, Team &team, Roster &roster, GameState &state,
                   const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries);
// Pre: `team` must be the party named by sortie.partyIndex, and the floor's objective must already
//      be in state.floorObjectives -- launchSortie is what puts it there. The sortie is not over.
// Post: Plays the floor out at once, with no regard for the calendar -- the game itself goes step by
//       step through catchUp; this is for tests/equivalence.cpp and the tests -- with advanceSortie, on a copy of `sortie`, and brings the party back with
//       returnSortie, so the whole chronicle is printed at the end, in one piece, and what it cost
//       reaches home there, once: essence (if anybody is back to carry it) and experience awarded, the dead struck from the roster and
//       entered in the Necropolis, the survivors' wounds kept, and state.highestFloor raised if the
//       floor was new and taken. Returns whether the floor was taken. `sortie` itself is left
//       untouched.
//       Takes no rng and must not: it builds its own from sortie.seed. That is what makes looking
//       twice give the same answer, and what stops anything the player did at home while the party
//       was away from reaching into the tower.

void catchUp(Postings &postings, Roster &roster, GameState &state,
             const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries,
             std::mt19937 &rng, const RealClock &realNow);
// Pre: Every sortie in state.sorties must name a party that still exists.
// Post: Brings the world up to the present, in two passes. First, every sortie plays every call it
//       owes by the game clock -- entering at leftAt + MARCH_MINUTES, then a step every STEP_MINUTES --
//       until it is over or the next one is not owed yet; that prints nothing. Then every sortie that
//       is over and whose returnAt has come is taken out of state.sorties and brought home
//       (returnSortie) -- printing everything that happened up there, in one go, because nobody was
//       watching. Right before each one comes back, home rests up to the moment it is back
//       (restUntil(returnAt)), while it is still in state.sorties and so left out; then it is taken
//       out, brought home, and the camp gets one tick, right after it: once per sortie back, never
//       per step and never per call. The order is the point: a knock at the camp and the maximum do
//       not commute, so the tick lands between the rest before the return and the rest after it.
//       Last, always, whether anyone came back or not, home rests up to the game clock
//       (restUntil(state.clock)), and state.rested is the clock. So rest is a function of the game
//       clock alone: those back rest from returnAt, whenever the call that hears of it comes, nobody
//       rests in the tower, and many calls give what one gives. If the
//       tick has anything to tell, it is told right after that return, under its own heading: a
//       blank line, "=== Meanwhile, at the training camp ===", and the camp's lines two spaces in.
//       A tick with nothing to tell prints nothing, heading included.
//       The first call of a run (state.caughtUpThisRun is false) tells what happened while the game
//       was closed: if it brings two sorties or more home, a blank line and "While you were away, N
//       sorties came to an end." come before the first of them. Any call sets caughtUpThisRun.
//       First the game clock is advanced to realNow() (advanceClock); what is due is then read from
//       the game clock alone.
//       When several are back at once they come home in the order of returnAt, not the order they
//       left; back at the same moment, the lower number goes first. Each one leaves
//       state.sorties only as its turn comes, so rest never reaches a unit still up there --
//       whether its sortie is due later or was due in this same call and is waiting for its turn.
//       The camp's tick and nothing else draws on `rng`: rest draws nothing.
//       A system clock that has been wound BACK does not move time at all (advanceClock).
//       Called on every redraw of the main menu and of the tower submenu, so it must be cheap and
//       must be safe to call when nothing is due -- which is nearly always.

std::string waitLineOf(int estimate, long long leftAt, long long now, int scale);
// Pre: scale >= 1.
// Post: What the waiting list says of a sortie that left at game second `leftAt` expecting `estimate`
//       game minutes, by the game clock `now`, with the clock running at `scale`. Past the estimate,
//       strictly (now > leftAt + 60 * estimate), "They should have been back by now."; otherwise
//       "Expected back <when>.", with the time left in REAL minutes (game seconds left / scale, a part
//       of a minute counted whole): 10 or less "any time now", 30 or less "within half an hour", 60 or
//       less "within the hour", under 90 "in about an hour", otherwise "in about N hours", N the hours
//       rounded to the nearest. Early is not told: a party back early simply comes back.
//       It takes what the player was told and the clock, and nothing of the sortie: it cannot read
//       when they will really be back, or what has happened up there, so it cannot give the outcome
//       away (tests/wait_text, oracle).

void printSorties(const GameState &state, const Barracks &barracks);
// Pre: Every sortie in state.sorties must name a party that still exists.
// Post: Prints one line per party currently inside the tower -- the sortie's number, which party,
//       the floor they went up to, and waitLineOf: roughly how long until they are due by their
//       estimate, at the scale this run goes at, or that they are late -- never by when they will
//       really be back, which would give the outcome away: "Sortie 7: Party 1 went up to floor 4.
//       Expected back in about 2 hours." -- or nothing at all when none are out. "Went
//       up", not "is on": it stays true whatever they are doing up there. This is the only place the
//       player is told that a sortie exists, so it runs before the menu, every time.
//       It reads nothing of what has happened up there (fs, chronicle, climbers, fallen, essence):
//       home waits for the party to be back to hear of it (decided 2026-12-16). The time is the game
//       clock as it stands, state.clock: it reads no clock of its own, so it says what catchUp, right
//       before it, has just seen.

bool partyIsAway(const GameState &state, int partyIndex);
// Pre: None.
// Post: Returns whether that party is inside the tower right now -- that is, whether any sortie in
//       state.sorties names it. A party that is away must not be sent again, disbanded, or have its
//       members moved: the sortie plays on a copy of the party taken as it entered, and returnSortie
//       writes that copy back over the same units and purges the same party. A member moved or
//       trained at home in the meantime would have what was done to it overwritten, or come back
//       to a party that no longer names it. Every guard in the game exists to keep that true.

bool unitIsAway(const GameState &state, const Barracks &barracks, int unitId);
// Pre: None.
// Post: Returns whether that unit is inside the tower right now. This is NOT "is in a party": a
//       party sitting in the barracks can be taken apart, trained and rebuilt freely. One line on
//       top of partyIsAway, through Barracks::teamOfUnit, which answers -1 for a unit in no party.

void inspectUnits(const Roster &roster, const GameState &state, const Barracks &barracks);
// Pre: None.
// Post: Asks "Inspect a unit?" until the player answers 0, printing the sheet of every unit named
//       (Unit::printUnit, told whether the unit is in the tower) or a notice if no unit has that id.
//       A unit at home below its maximum gets "Wounds: should mend in about 6 hours" on its sheet:
//       mendsAt from the clock, in the waiting list's words and this run's real minutes (6c-4). Whole,
//       or in the tower, where nobody mends and the sheet is as they left, it gets none.
//       Behind both View the roster and View the parties, so a unit reads the same from either.

std::vector<int> awayUnitIds(const GameState &state, const Barracks &barracks);
// Pre: Every sortie in state.sorties must name a party that still exists.
// Post: Returns the ids of every unit inside the tower right now -- the members of each party that
//       has a sortie in state.sorties, in sortie order, the fallen among them until the party is
//       back -- and an empty vector when nobody is out. This is who must not be touched at home:
//       restUntil leaves it out, so that rest never reaches a unit whose state belongs to a sortie
//       that is not back yet.

void disbandParty(Postings &postings, GameState &state, int index);
// Pre: 0 <= index < postings.barracks().count() (throws std::out_of_range otherwise), and that
//      party must not be in the tower (throws std::runtime_error otherwise).
// Post: The party is gone and its members belong to no party. Every sortie still names the SAME
//       party it named before: those with a higher index are moved down by one, in step with the
//       Barracks. The only way to disband a party -- calling Barracks::disband directly while a
//       sortie is out leaves that sortie pointing at somebody else's party.

#endif