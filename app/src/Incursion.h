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

int sortieMinutes(int floor);
// Pre: floor >= 1.
// Post: The 6a placeholder for how long a sortie to `floor` takes, in game minutes: the march up and
//       back, 15 minutes a floor each way, plus a flat hour on the floor. It is still both the estimate
//       launchSortie stores and how long a sortie really takes; 6c-3b replaces it. loadGame gives it
//       as the estimate to a sortie from a save older than the estimate.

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
//       nothing at all otherwise) and asks for confirmation. Returns the Sortie they left on, or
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
//       It stores what the player is to expect, sortie.estimate (sortieMinutes for now), and a copy of
//       what a scout had said about the floor, sortie.report, if anything (state.floorReports): the
//       party goes up with what was known as they left, whatever is learned at home after.
//       The moment they leave is the game clock's, advanced (advanceClock) to realNow() as the player
//       says yes, and not before: the dialogue can take as long as the player likes.

// What one step of a floor came to. Ongoing goes first on purpose: it is what a forgotten
// initialisation gets, and one step too many costs a round, while a floor wrongly taken is a
// reward nobody earned.
enum class StepResult {
    Ongoing,            // the floor is not over: call again
    Cleared,            // the floor is taken, even if it took them afterwards (see clearFloor)
    Lost,               // the floor held them: wiped, driven off, or out of rounds
};

StepResult advanceSortie(Sortie &sortie, const Team &team, const Roster &roster, const GameState &state,
                         const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries);
// Pre: `team` must be the party named by sortie.partyIndex, sortie.number must be set (the graves
//      carry it), and the floor's objective must already be in
//      state.floorObjectives (throws std::out_of_range otherwise). The sortie carries its party
//      exactly when it is on its floor (sortie.fs), as launchSortie makes it and loadGame lets it
//      through. Calling again after Cleared or Lost is a bug.
// Post: Does ONE thing per call. If the party has not entered yet (sortie.fs is empty) it enters --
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
//       now: sortie.essence is added to state.essence; each of sortie.fallen, in the order they fell,
//       is inscribed in the Necropolis and taken off the roster; each of sortie.climbers replaces its
//       unit on the roster as it came down (wounds, injuries, traits, experience, level); the party is
//       purged of its dead; and state.highestFloor rises if the floor was new and taken. Only then
//       is it told, in this order: the heading, "=== Sortie N: <party>, floor F ===", which gives
//       nothing away; sortie.chronicle; "<Name>'s name is cut into the Necropolis." for each of
//       sortie.fallen, in the order they fell; the result, with the record and the essence; and
//       those who came back -- or, if nobody did, "No one came back to tell it. The tower
//       remembers.". Nothing is printed, saved or read in between.
//       By the Pre the sortie carries its party: advanceSortie copies it as they enter, and the
//       check above holds it to that.
//       The sortie is left as it was; dropping it, and the chronicle with it, is the caller's job.

bool resolveSortie(const Sortie &sortie, Team &team, Roster &roster, GameState &state,
                   const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries);
// Pre: `team` must be the party named by sortie.partyIndex, and the floor's objective must already
//      be in state.floorObjectives -- launchSortie is what puts it there.
// Post: Plays the floor out with advanceSortie, on a copy of `sortie`, and brings the party back with
//       returnSortie, so the whole chronicle is printed at the end, in one piece, and what it cost
//       reaches home there, once: essence and experience awarded, the dead struck from the roster and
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
// Post: Brings the world up to the present. Any sortie whose time is up is taken out of
//       state.sorties and played out -- printing everything that happened up there, in one go,
//       because nobody was watching. Each one that comes back gets one tick of the camp and one rest
//       of its own, right after it: once per sortie back, never per step and never per call. If the
//       tick has anything to tell, it is told right after that return, under its own heading: a
//       blank line, "=== Meanwhile, at the training camp ===", and the camp's lines two spaces in.
//       A tick with nothing to tell prints nothing, heading included.
//       First the game clock is advanced to realNow() (advanceClock); what is due is then read from
//       the game clock alone.
//       When several are due at once they are played out in the order they came back, not the
//       order they left; back at the same moment, the lower number goes first. Each one leaves
//       state.sorties only as its turn comes, so the rest that resting heals never includes a unit
//       still up there -- whether its sortie is due later or was due in this same call and is
//       waiting for its turn.
//       A system clock that has been wound BACK does not move time at all (advanceClock).
//       Called on every redraw of the main menu and of the tower submenu, so it must be cheap and
//       must be safe to call when nothing is due -- which is nearly always.

void printSorties(const GameState &state, const Barracks &barracks);
// Pre: Every sortie in state.sorties must name a party that still exists.
// Post: Prints one line per party currently inside the tower -- the sortie's number, which party,
//       the floor they went up to, and roughly how long until they are due by their estimate -- never
//       by when they will really be back, which would give the outcome away: "Sortie 7: Party 1 went
//       up to floor 4. Expected back in about 2 hours." -- or nothing at all when none are out. "Went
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
//       Behind both View the roster and View the parties, so a unit reads the same from either.

std::vector<int> awayUnitIds(const GameState &state, const Barracks &barracks);
// Pre: Every sortie in state.sorties must name a party that still exists.
// Post: Returns the ids of every unit inside the tower right now -- the members of each party that
//       has a sortie in state.sorties, in sortie order, the fallen among them until the party is
//       back -- and an empty vector when nobody is out. This is who must not be touched at home:
//       catchUp hands it to Roster::healRested so that resting never reaches a unit whose state
//       belongs to a sortie that is not back yet.

void disbandParty(Postings &postings, GameState &state, int index);
// Pre: 0 <= index < postings.barracks().count() (throws std::out_of_range otherwise), and that
//      party must not be in the tower (throws std::runtime_error otherwise).
// Post: The party is gone and its members belong to no party. Every sortie still names the SAME
//       party it named before: those with a higher index are moved down by one, in step with the
//       Barracks. The only way to disband a party -- calling Barracks::disband directly while a
//       sortie is out leaves that sortie pointing at somebody else's party.

#endif