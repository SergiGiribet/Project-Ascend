#ifndef SORTIE_H
#define SORTIE_H

#include "FloorState.h"
#include "Necropolis.h"
#include "Scouting.h"
#include "Unit.h"

#include <optional>
#include <random>
#include <string>
#include <vector>

// What one step of a floor came to. Ongoing goes first on purpose: it is what a forgotten
// initialisation gets, and one step too many costs a round, while a floor wrongly taken is a
// reward nobody earned.
enum class StepResult {
    Ongoing,            // the floor is not over: call again
    Cleared,            // the floor is taken, even if it took them afterwards (see clearFloor)
    Lost,               // the floor held them: wiped, driven off, or out of rounds
};

// One of the party who fell up there: the grave as it will read, made at the moment of the fall, and
// which unit it was, so that the roster knows who to let go of once home hears of it.
struct Fallen {
    int unitId = 0;
    DeathRecord record{};
};

// A party that is inside the tower right now.
//
// What is stored here is only what cannot be worked out again: the sortie's number, which party
// went, where, when they left, what they were expected to take, what the scout had said and the
// seed -- and, once they are on the floor, how many calls they have played and what the last one
// came to, where the floor stands, where the rng's sequence has got to, the chronicle of the steps
// already played and the party as it stands up there. When each step is owed and when they are back
// are worked out from these whenever anyone asks (returnAt), never stored.
//
// The base stays fully playable while a party is up there, and what happens up there reaches home
// only when the party is back (decided 2026-12-16). So the sortie carries its party: as they enter,
// it copies each member from the roster (climbers), and every step plays on those copies -- a wound
// lands on the copy, a level is gained by the copy, the essence the floor pays waits here (essence),
// and a unit that falls leaves the copies for `fallen`, with its grave already dug from the copy as
// it was at that moment. Home sees none of it: the units stay on the roster as they left, the dead
// among them, and are counted as they always were. returnSortie brings all of it home at once.
// What must still hold is that nothing at home reaches in either -- the party cannot be changed while
// it is away, and rest (restUntil) leaves out awayUnitIds, so that it does not touch the units whose
// state is the sortie's: nobody rests in the tower, neither the copies nor the units at home as they
// left. They rest from the moment they are back, returnAt, whenever home hears of it (6c-4).
//
// The save tells what has already happened up there, and in plain words: the chronicle is in it. It
// does not tell how a floor still in progress ends: the rolls to come have not been made, and the
// outcome does not exist anywhere until it is played.
struct Sortie {
    int number = 0;                 // Which sortie this is, counted from the first ever sent: the heading
                                    // and the graves carry it. launchSortie gives it when they set out
                                    // and it never changes. 0 means it has none, which is how a sortie
                                    // from an older save arrives; loadGame gives it one.
    int partyIndex = -1;            // Index into Barracks; a party has at most one sortie at a time.
                                    // Kept valid across disbands by disbandParty, which is the only
                                    // thing allowed to make indices shift.
    int floor = 0;                  // Which floor they went to.
    long long leftAt = 0;           // GameState::clock at the moment they left: GAME seconds, so a
                                    // scale changed later does not move it (advanceClock).
    int estimate = 0;               // How long the player was told to expect, in GAME minutes, fixed
                                    // as they leave: what the waiting list counts down from. It is
                                    // not when they are back -- that comes out of the sortie itself
                                    // (returnAt) -- but what was known as they left (estimateMinutes
                                    // of knownObjective). Above 0: the march alone is an hour.
    std::optional<Report> report;   // What a scout had said about the floor when they left, if anyone
                                    // had: copied from GameState::floorReports as they go, so that a
                                    // scout sent up after them cannot change what they find (it is
                                    // what enterFloor holds the floor against).
    unsigned int seed = 0;          // Seeds rng when the party enters the floor, and only then, so the
                                    // sortie is reproducible and does NOT depend on what the player did
                                    // at home while they were away.
    int played = 0;                 // How many times advanceSortie has been called on it, entering
                                    // included: 0 until they enter, and the next call is owed at
                                    // leftAt + MARCH_MINUTES + STEP_MINUTES * played (catchUp).
    StepResult result = StepResult::Ongoing;  // What the last call came to. Once it is not Ongoing
                                    // the floor is over, no call is owed any more, and the party is
                                    // on its way down, or the news of them is (returnAt).
    std::optional<FloorState> fs;   // nullopt until the party enters the floor; from then on, where
                                    // the floor stands between one step and the next.
    std::mt19937 rng;               // Means nothing until fs has a value: entering seeds it from seed,
                                    // and every step draws from it, so mid-floor it carries the
                                    // sequence on from where it stopped.
    std::string chronicle;          // What has happened up there so far, as the player will read it when
                                    // the party is back (returnSortie). Empty until they enter. Whole
                                    // lines only, the last one ended too: the save stores it by lines.
                                    // Plain text, no colour codes: colour belongs to whoever prints it.
    std::vector<Unit> climbers;     // The party as it stands up there, one copy per member still alive,
                                    // in the party's order. Empty until the party enters (advanceSortie
                                    // takes the copy); empty again if the floor takes them all.
    std::vector<Fallen> fallen;     // Those who fell up there, in the order they fell. Their units are
                                    // still on the roster: returnSortie takes them off, and inscribes
                                    // the graves in this order.
    int essence = 0;                // What the tower has paid them so far: the floor, and a Retrieve's
                                    // extra. returnSortie adds it to GameState::essence if anybody
                                    // comes back to carry it; with nobody back it stays up there.
};

// Whether the sortie carries its party yet: once it does, climbers and fallen between them hold every
// member, so they cannot both be empty -- a party with nobody in it is never sent. It does exactly
// when fs has a value: the copy is taken as they enter, and loadGame refuses a save where the two
// disagree.
inline bool carriesParty(const Sortie &sortie)
{
    return !sortie.climbers.empty() || !sortie.fallen.empty();
}

#endif