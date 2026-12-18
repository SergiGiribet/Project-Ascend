// Resolution equivalence harness. NOT part of the game build (tasks.json compiles main.cpp and
// src/*.cpp only); run it through tests/equivalence.sh, never on its own.
//
// What it is for: proving that a refactor of the resolution changed NOTHING the player can see or
// the game can remember. It plays a fixed grid of sorties -- every mission type, a spread of
// difficulties, many seeds -- each on a freshly built world, and prints everything: the chronicle
// the console shows, and then the state left behind (every unit's health, level, experience,
// traits and injuries by name; who is left in the party, in order; essence; the record; every
// grave in full). The script compiles it once against a baseline commit and once against the
// working tree and diffs the two outputs. Identical output, character for character, is the pass.
//
// The grid is played twice. The first time every world starts with an empty Necropolis, as it always
// has. The second time, on fewer seeds, each world remembers two graves from before -- a party's and
// a scout's -- so the Generator echoes them: some of the party carry a hook, which is printed with the
// unit, and the graves this sortie digs go behind the old ones.
//
// A grid that never reaches a case proves nothing about it, so the run also counts the sorties
// with a death, with a permanent injury, with essence found beyond a Retrieve's objective, and
// with the floor taken and nobody left; and, in the second pass, the sorties that set out with a
// hook in the party, those that come back with one, and those that add a grave to the old ones. The
// counts go to stderr, outside the diff, and any of them at 0 makes it exit 1, which stops the
// script. Each case is counted on its own, not in combination: of the sorties taken with nobody
// left, only two are Retrieves, and neither found extra, so this grid cannot see a Retrieve's extra
// lost when nobody is back.
// tests/taken_by_nobody.cpp does, and has to keep passing alongside this one.
//
// incursionCount is NOT printed: when a sortie gets its number is the game's business. The number
// itself is, in the heading and on the graves.
//
// It only uses the public API (resolveSortie, Sortie, Generator, Roster, Barracks, GameState), so
// the same file compiles against old and new sources as long as that API holds. If a refactor has
// to change it, this file changes in the same commit and the baseline is re-read against it.
// The exception is giveNumber: a sortie's number used to be taken from the counter when the party
// entered and is now given before, so it is set only where the sources have the field.
#include "Incursion.h"
#include "Generator.h"
#include "Utils.h"

#include <algorithm>
#include <iostream>

// Gives the sortie its number as launchSortie does, in sources where Sortie has one. The second
// overload is what is left when `s.number` does not compile; the int and the long make the first one
// the better match when it does.
template <typename S>
static auto giveNumber(S &s, GameState &state, int) -> decltype(s.number, void())
{
    s.number = ++state.incursionCount;
}

template <typename S>
static void giveNumber(S &, GameState &, long)
{
}

static const char *typeName(ObjectiveType t)
{
    switch (t)
    {
    case ObjectiveType::Slay:     return "Slay";
    case ObjectiveType::Hold:     return "Hold";
    case ObjectiveType::Retrieve: return "Retrieve";
    case ObjectiveType::Rescue:   return "Rescue";
    }
    return "?";
}

static void printState(const Roster &roster, const Team &party, const GameState &state)
{
    std::cout << "--- state: essence " << state.essence << ", record " << state.highestFloor
              << ", dead " << state.necropolis.records().size() << std::endl;
    for (const DeathRecord &d : state.necropolis.records())
    {
        std::cout << "  grave: " << d.name << ", floor " << d.floorDied << ", sortie " << d.turn
                  << ", " << d.cause << " |";
        for (const std::string &s : d.skills)
            std::cout << " " << s;
        std::cout << std::endl;
    }
    std::cout << "  party:";
    for (int id : party.getMembersIds())
        std::cout << " " << id;
    std::cout << std::endl;
    for (const Unit &u : roster.units())
    {
        std::cout << "  [" << u.getId() << "] lv " << u.getLevel() << " xp " << u.getExperience()
                  << " hp " << u.getStats().getHealth() << "/" << u.getStats().getMaxHealth()
                  << " str " << u.getStats().getStrength() << " con " << u.getStats().getConstitution()
                  << " |";
        for (const std::string &s : u.getSkills())
            std::cout << " " << s;
        std::cout << " | injuries " << u.getInjuries().size();
        for (const Injury &injury : u.getInjuries())
            std::cout << ", " << injury.name;
        if (!u.getHook().empty()) // only the second pass has any: the first prints as it always did
            std::cout << " | hook " << u.getHook();
        std::cout << std::endl;
    }
}

int main()
{
    const std::vector<Encounter> encounters = loadEncounters("resources/encounters.txt");
    const std::vector<Injury> injuries = loadInjuries("resources/injuries.txt");

    const ObjectiveType types[] = {ObjectiveType::Slay, ObjectiveType::Hold,
                                   ObjectiveType::Retrieve, ObjectiveType::Rescue};
    // Difficulty as a percentage of what the party rolls before luck (power + fit), from walkover
    // to hopeless and dense around parity -- luck spans +-1/6, so the interesting outcomes (a Hold
    // that half breaks, a Slay one blow short) live between 85 and 115. The party varies with the
    // seed (size, summoning tier, wounds, greed) for the same reason: every branch has to fire.
    // LAST_LEGS is a row apart: a floor far too easy for one unit on 1 HP. They take it, and any
    // incident on the way out kills them: a floor taken with nobody left, which the rest of the
    // grid hardly ever reaches.
    const int LAST_LEGS = 40;
    const int percents[] = {LAST_LEGS, 60, 85, 92, 97, 100, 103, 108, 115, 140};
    const int SEEDS = 30;
    const int SEEDS_REMEMBERED = 15; // the second pass, with two graves from before

    int cases = 0;
    int withDeath = 0, withInjury = 0, withExtra = 0, takenByNobody = 0;
    int withHookUp = 0, withHookBack = 0, withGraveAdded = 0;
    for (const bool remembered : {false, true})
    for (ObjectiveType type : types)
        for (int percent : percents)
            for (int seed = 1; seed <= (remembered ? SEEDS_REMEMBERED : SEEDS); ++seed)
            {
                // A fresh world per case. The generator seed varies with the case so the party's
                // traits vary too: Retrieve's pushesOn and every traitFit depend on them.
                Roster roster;
                GameState state;
                Barracks barracks;
                std::mt19937 genRng(static_cast<unsigned int>(seed * 7919 + percent));
                Generator gen("resources", genRng);
                barracks.create("A");
                state.incursionCount = seed; // so a grave's sortie number is not 1 in every case
                if (remembered)
                {
                    // One of the party's, from the last sortie sent, and a scout's, who has no sortie.
                    state.necropolis.addRecord(DeathRecord{"Odile Marsh", 3, "taken by an accident too strange to explain",
                                                           seed, {"Brave", "Greedy"}});
                    state.necropolis.addRecord(DeathRecord{"Tobias Venn", 4, "lost scouting the floor alone", 0,
                                                           {"Alert"}});
                }
                // One unit more than the party takes: the first on the roster stays at home. The
                // rest join from the last to the first, so a party of two or more is never in the
                // roster's order. A copy of the wrong units, or in the wrong order, plays differently.
                const bool lastLegs = percent == LAST_LEGS;
                const int partySize = lastLegs ? 1 : 1 + seed % 4;
                for (int i = 0; i <= partySize; ++i)
                {
                    int id = state.nextUnitId++;
                    roster.addUnit(gen.generateUnit(id, state.necropolis, SUMMON_TIERS[seed % 3]));
                    Unit &u = roster.findUnitById(id);
                    if (lastLegs)
                        u.takeDamage(u.getStats().getMaxHealth() - 1);
                    else if (seed % 4 == 1) // already hurt: wipes and deaths need a party that can break
                        u.takeDamage(u.getStats().getMaxHealth() * 3 / 4);
                    if (seed % 5 == 0) // greedy enough that Retrieve stays until it is caught
                    {
                        u.addSkill("Greedy");
                        u.addSkill("Curious");
                    }
                }
                for (int i = partySize; i > 0; --i)
                    barracks.assign(roster.units().at(i).getId(), 0, roster);

                // What the game's floorRoll adds up before luck: teamPower + teamFit.
                int expected = 0;
                for (int id : barracks.at(0).getMembersIds())
                {
                    const Unit &u = roster.findUnitById(id);
                    expected += u.getStats().getStrength() + u.getStats().getConstitution()
                                + traitFit(type, u.getSkills());
                }
                const int difficulty = std::max(10, expected * percent / 100);

                const int floors[] = {2, 6, 14};
                const int floor = floors[(seed / 3) % 3]; // awards, experience and incidents scale with it
                const int rounds = 3 + seed % 3;       // Hold and Rescue only; 0 otherwise, as makeObjective does
                const bool counted = type == ObjectiveType::Hold || type == ObjectiveType::Rescue;
                state.floorObjectives[floor] = Objective{type, difficulty, counted ? rounds : 0};

                Sortie sortie;
                giveNumber(sortie, state, 0);
                sortie.partyIndex = 0;
                sortie.floor = floor;
                sortie.departedAt = 0;
                sortie.seed = static_cast<unsigned int>(seed * 104729 + difficulty * 31 + static_cast<int>(type));

                const int essenceBefore = state.essence;
                const size_t gravesBefore = state.necropolis.records().size();
                bool hookUp = false;
                for (int id : barracks.at(0).getMembersIds())
                    hookUp = hookUp || !roster.findUnitById(id).getHook().empty();
                std::cout << "##### " << typeName(type) << " " << percent << "% d" << difficulty << " floor " << floor
                          << " seed " << sortie.seed << (remembered ? " remembered" : "") << std::endl;
                bool cleared = resolveSortie(sortie, barracks.at(0), roster, state, encounters, injuries);
                std::cout << "--- cleared: " << (cleared ? "yes" : "no") << std::endl;
                printState(roster, barracks.at(0), state);
                ++cases;

                bool injured = false;
                for (const Unit &u : roster.units())
                    injured = injured || !u.getInjuries().empty();
                if (injured) ++withInjury;
                const bool died = state.necropolis.records().size() > gravesBefore;
                if (died) ++withDeath;
                if (hookUp) ++withHookUp;
                for (int id : barracks.at(0).getMembersIds())
                    if (!roster.findUnitById(id).getHook().empty())
                    {
                        ++withHookBack;
                        break;
                    }
                if (died && gravesBefore > 0) ++withGraveAdded;
                // A taken floor pays its own number; on a Retrieve, anything above that is extra.
                if (cleared && state.essence > essenceBefore + floor) ++withExtra;
                if (cleared && barracks.at(0).getMembersIds().empty()) ++takenByNobody;
            }

    std::cerr << cases << " cases: " << withDeath << " with a death, " << withInjury
              << " with a permanent injury, " << withExtra << " with extra essence, " << takenByNobody
              << " taken with nobody left; with graves from before, " << withHookUp
              << " set out with a hook, " << withHookBack << " came back with one, " << withGraveAdded
              << " added a grave" << std::endl;
    if (withDeath == 0 || withInjury == 0 || withExtra == 0 || takenByNobody == 0 || withHookUp == 0
        || withHookBack == 0 || withGraveAdded == 0)
    {
        std::cerr << "FAIL: one of those is 0, so the grid proves nothing about it" << std::endl;
        return 1;
    }
    return 0;
}
