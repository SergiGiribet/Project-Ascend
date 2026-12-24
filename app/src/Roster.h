// Roster (GDD §3.3) is the collection of all LIVING units in the game.
// It wraps a std::vector<Unit> and is the single owner of every Unit object: any other class that needs a unit
// refers to it by id and asks this class to resolve it.
//
// Responsibilities:
//   - Add a newly invoked unit (takes ownership).
//   - Find a unit by id (lookup used by Team and the incursion logic).
//   - Remove a unit by id (permadeath: called AFTER the Necropolis has recorded the death).
//   - Print the full roster (for the "View stats" menu).
//
// Invariant: every unit stored here is alive; ids are unique within the collection.

#ifndef ROSTER_H
#define ROSTER_H

#include "Unit.h"
#include <map>
#include <vector>
#include <iostream>

class Roster
{
public:
    // Constructor -------------------------------------------------------------------------------------------------------------------------------------------------------------------
    Roster();
    // Pre: None
    // Post: Creates an empty roster.

    // Consultors --------------------------------------------------------------------------------------------------------------------------------------------------------------------
    Unit &findUnitById(int id);
    // Pre: id must be a valid unit id (throws std::runtime_error otherwise).
    // Post: Returns a reference to the unit with the specified id; changes made through it affect
    //       the roster. The reference is invalidated by addUnit/removeUnitById: use it
    //       immediately, never store it.

    const Unit &findUnitById(int id) const;
    // Pre: id must be a valid unit id (throws std::runtime_error otherwise).
    // Post: Returns a read-only reference to the unit with the specified id. Same lifetime rule
    //       as the non-const overload: invalidated by addUnit/removeUnitById.

    bool contains(int id) const;
    // Pre: None
    // Post: Returns true if a unit with the specified id is in the roster; false otherwise.

    int size() const;
    // Pre: None
    // Post: Returns how nay units are on the roster.

    const std::vector<Unit> &units() const;
     // Pre: None
    // Post: Returns a read-only view of every unit on the roster, in the order they were added.
    //       Invalidated by addUnit/removeUnitById, like every other reference into the roster.
    
    // Modifiers ------------------------------------------------------------------------------------------------------------------------------------------------------------------------
    void addUnit(const Unit &unit);
    // Pre: unit must be a valid Unit object with a unique id.
    // Post: Adds the unit to the roster, taking ownership of it.

    void removeUnitById(int id);
    // Pre: None
    // Post: Removes the unit with the specified id from the roster; does nothing if no unit has that id.

    void mend(long long amount, const std::vector<int> &notMendingIds);
    // Pre: amount >= 0.
    // Post: Every unit NOT in notMendingIds gains `amount` health, never above its maximum; units in
    //       the list do not change. Nothing else moves: not the maximum, not STR or CON, and never a
    //       permanent injury. Who is left out is the caller's business, not the roster's: restUntil
    //       passes every unit in the tower, whose state belongs to its sortie until the party is back.

    // Display --------------------------------------------------------------------------------------------------------------------------------------------------------------------------
    void printRoster(const std::map<int, std::string> &partyTags, const std::vector<int> &trainerIds,
                     const std::vector<int> &traineeIds, const std::vector<int> &awayIds) const;
    // Pre: awayIds holds the units in the tower right now (awayUnitIds), each of them in partyTags.
    // Post: Prints one line per unit, or a notice if the roster is empty. Each unit is colored
    //       and tagged by its current role (mutually exclusive, checked in this order): id
    //       present in partyTags -> cyan, tagged with THAT party's name, so the screen says which
    //       party a unit belongs to and not merely that it belongs to one; else in trainerIds ->
    //       magenta "[trainer]"; else in traineeIds -> blue "[trainee]"; otherwise printed plain.
    //       The HP is a healthFigure: painted if the unit is not whole, and then the role's color again.
    //       Any permanent injuries are appended in red as "{name (-cost), ...}".
    //       A unit in awayIds gets towerLine instead, in cyan, with no figures: what home has of it is
    //       how it left, and what has happened to it since is up there until the party is back -- the
    //       fallen among them look exactly like the living (decided 2026-12-16). Its injuries follow
    //       as for anyone else: they are the ones it left with, and a missing hand stays missing
    //       (Girquell, 2026-12-18). Injuries taken up there are on the sortie's copy, not here.

private:
    std::vector<Unit> units_;
    // Invariant: every unit in this vector is alive; ids are unique within the collection.
};

std::string towerLine(const Unit &unit, const std::string &partyName);
// Pre: None.
// Post: Returns the line a list gives a unit whose party is in the tower, without colour or newline:
//       "  [3] Beatrice (2*) [Party 1, in the tower]". The same in every list, and for the living and
//       the fallen alike: home does not know which is which until the party is back.

#endif // ROSTER_H