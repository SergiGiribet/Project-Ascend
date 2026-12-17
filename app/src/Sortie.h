#ifndef SORTIE_H
#define SORTIE_H

#include "FloorState.h"
#include "Necropolis.h"
#include "Unit.h"

#include <optional>
#include <random>
#include <string>
#include <vector>

// One of the party who fell up there: the grave as it will read, made at the moment of the fall, and
// which unit it was, so that the roster knows who to let go of once home hears of it.
struct Fallen {
    int unitId = 0;
    DeathRecord record{};
};

// A party that is inside the tower right now.
//
// What is stored here is only what cannot be worked out again: the sortie's number, which party
// went, where, when they left and the seed -- and, once they are on the floor, where the floor
// stands, where the rng's sequence has got to and the chronicle of the steps already played. How
// long the sortie takes and when they are due are worked out from these whenever anyone asks, never
// stored.
//
// A sortie is played on the REAL units, not on copies: the party is physically in the tower, and
// every step it plays hurts the people in it, there and then. What must hold is that nothing at
// home reaches in -- Roster::healRested is handed awayUnitIds for exactly that.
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
    long long departedAt = 0;       // nowSeconds() at the moment they left. Real time, not game time.
    unsigned int seed = 0;          // Seeds rng when the party enters the floor, and only then, so the
                                    // sortie is reproducible and does NOT depend on what the player did
                                    // at home while they were away.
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
                                    // in the party's order. Empty until the party enters.
    std::vector<Fallen> fallen;     // Those who fell up there, in the order they fell.
    int essence = 0;                // What the tower has paid them so far, not yet home.
};

// Whether the sortie carries its party yet: once it does, climbers and fallen between them hold every
// member, so they cannot both be empty -- a party with nobody in it is never sent.
inline bool carriesParty(const Sortie &sortie)
{
    return !sortie.climbers.empty() || !sortie.fallen.empty();
}

#endif