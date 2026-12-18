// Necropolis is the memory of the fallen. It does NOT store dead Unit objects: on permadeath the Unit is
// destroyed for real, and only its story remains here as a DeathRecord (name, where and how it died, when,
// and the traits it had). This is both the thematic point of the game (§3.2 of the GDD) and the mechanical
// heart of Fase 0: future invocations can be "marked" by a fallen one (the hook, step 6 of the plan).
//
// DeathRecord (lightweight struct):
//   - name        : who it was.
//   - floorDied   : where it fell.
//   - cause       : short text ("ambushed on floor 4").
//   - turn        : the number of the sortie it fell on. Not an order: with two parties out, the one
//                   sent later can be back first. A scout goes up without a sortie of their own and
//                   gets 0, which prints no number. A scout's grave from an older save carries the
//                   number of the last sortie sent, and nothing tells it apart from a party's.
//   - skills      : traits it had, to generate "marked" successors.
//
// Responsibilities:
//   - makeDeathRecord(const Unit &u, int floor, const std::string &cause, int turn): the grave a unit
//     gets, built from the unit as it is at that moment. A sortie makes it when one of its party falls,
//     from its own copy, and keeps it until the party is back (Sortie::fallen).
//   - addDeath(...): makes the record and appends it, for a death home learns of at once -- today, the
//     scout. Called JUST BEFORE the roster erases the unit (register first, then remove).
//   - addRecord(record): appends a record made earlier -- by a sortie, on its return, or by the save.
//   - pickRandom(rng): returns a random record, used by the generator to create hooks (step 6).
//   - print(): lists the fallen (for the "Visit Necropolis" menu), "(sortie N)" after the floor, or
//     nothing for a grave with no sortie.
//
// Invariant: records are append-only; the Necropolis never shrinks during a session. Their order is the
// order home learned of the deaths, which is not always the order they happened in.

#ifndef NECROPOLIS_H
#define NECROPOLIS_H

#include "Unit.h"

#include <string>
#include <vector>
#include <random>

struct DeathRecord {
    std::string name;
    int floorDied;
    std::string cause;
    int turn;
    std::vector<std::string> skills;
};

DeathRecord makeDeathRecord(const Unit &unit, int floor, const std::string &cause, int turn);
// Pre: None.
// Post: Returns the grave of `unit` as it is now: its name and its traits at this moment, plus floor,
//       cause and turn. Appends nothing anywhere: where the record goes, and when, is the caller's.

class Necropolis {
    public:
        Necropolis();
        // Pre: None
        // Post: Creates an empty necropolis.

        void addDeath(const Unit &unit, int floor, const std::string &cause, int turn);
        // Pre: unit must still exist (call BEFORE removing it from the roster).
        // Post: Appends makeDeathRecord(unit, floor, cause, turn) to the registry. For a death home
        //       learns of the moment it happens -- the scout's. A party's dead do not come here: their
        //       graves are made in the tower and wait in the sortie until the party is back.

        void addRecord(const DeathRecord &record);
        // Pre: None.
        // Post: Appends record as it is. For a record made earlier, when there is no unit left to
        //       build it from: returnSortie, with the graves its party dug up there, in the order they
        //       fell; and loadGame. Keeping this apart from addDeath is what stops either of them from
        //       having to invent a grave from a unit that is not what it was when it fell.

        bool empty() const;
        // Pre: None
        // Post: Returns true if no death has been recorded yet; false otherwise.

        const DeathRecord &pickRandom(std::mt19937 &rng) const;
        // Pre: the necropolis must not be empty (throws std::runtime_error otherwise).
        // Post: Returns a random death record (used by the generator for hooks).

        void print() const;
        // Pre: None
        // Post: Lists the fallen in the order home learned of them, each grave with the number of the
        //       sortie it fell on, or none if its turn is 0 (a scout's). If there are none, prints a
        //       notice that stays true while a party's dead wait up there: it says no name has been
        //       written, not that nobody has fallen.

        const std::vector<DeathRecord> &records() const;
        // Pre: None
        // Post: Returns a read-only view of every death, in the order home learned of them.

    private:
        std::vector<DeathRecord> records_;
};

#endif