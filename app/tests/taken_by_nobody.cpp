// Floor taken, nobody back. NOT part of the game build (tasks.json compiles main.cpp and src/*.cpp
// only); it builds its own world in memory and never touches app/save.txt. From the repo root,
// with build/ (ignored by git) as the scratch directory:
//
//   mkdir -p build/taken_by_nobody && cp -r app/resources build/taken_by_nobody/
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/taken_by_nobody.cpp app/src/*.cpp -o build/taken_by_nobody/taken_by_nobody
//   (cd build/taken_by_nobody && ./taken_by_nobody)
//
// Exit 0 and "PASS" is the pass.
//
// The rule, as the game plays today: if the party takes the floor and then the way out takes the
// last of them, everything the floor gave still reaches home -- the record, the floor's essence
// and whatever extra a Retrieve had found -- and the closing lines say so. Whether the essence
// should come home with nobody left to carry it is an open design question. This test is here so
// that the answer can only change on purpose. Its counterpart is retrieve_wipe.cpp: dying BEFORE
// the floor is done loses it.
//
// The setup makes the case common: one unit, far too strong for the floor and on 1 HP, so any
// incident on the way out kills them. They are Greedy, so a Retrieve stays for more. Somebody else
// is at home, first on the roster. Every mission must reach the case, and some Retrieve must reach
// it with extra essence, or this proves nothing.
#include "Incursion.h"

#include <iostream>
#include <sstream>

int main()
{
    const std::vector<Encounter> encounters = loadEncounters("resources/encounters.txt");
    const std::vector<Injury> injuries = loadInjuries("resources/injuries.txt");
    const int SEEDS = 500;
    const int FLOOR = 5; // deep enough for a Retrieve to find extra: floor / 2 each time
    const int ESSENCE = 100;

    const ObjectiveType types[] = {ObjectiveType::Slay, ObjectiveType::Hold,
                                   ObjectiveType::Retrieve, ObjectiveType::Rescue};
    const char *names[] = {"Slay", "Hold", "Retrieve", "Rescue"}; // in the same order

    int wrong = 0;
    int unreached = 0;
    int withExtra = 0;
    for (int t = 0; t < 4; ++t)
    {
        int reached = 0;
        for (unsigned seed = 0; seed < SEEDS; ++seed)
        {
            Roster roster;
            Unit home(1);
            home.setName("Home");
            roster.addUnit(home);
            Unit climber(2);
            climber.setName("Climber");
            climber.setStats(Stats(1, 100, 500, 500));
            climber.addSkill("Greedy");
            roster.addUnit(climber);
            Barracks barracks;
            const int party = barracks.create("P");
            barracks.assign(2, party, roster);

            GameState state;
            state.essence = ESSENCE;
            state.highestFloor = FLOOR - 1;
            const bool counted = types[t] == ObjectiveType::Hold || types[t] == ObjectiveType::Rescue;
            state.floorObjectives[FLOOR] = Objective{types[t], 60, counted ? 3 : 0};
            Sortie sortie;
            sortie.partyIndex = party;
            sortie.floor = FLOOR;
            sortie.seed = seed;

            StepResult result;
            do
            {
                result = advanceSortie(sortie, barracks.at(party), roster, state, encounters, injuries);
            } while (result == StepResult::Ongoing);

            std::streambuf *old = std::cout.rdbuf();
            std::ostringstream told;
            std::cout.rdbuf(told.rdbuf());
            returnSortie(sortie, result == StepResult::Cleared, barracks.at(party), roster, state);
            std::cout.rdbuf(old);

            // Asked only once the party is back: what matters is what reaches home, not when.
            if (result != StepResult::Cleared || !barracks.at(party).getMembersIds().empty())
                continue;
            ++reached;

            int extra = 0;
            if (const RetrieveState *rs = std::get_if<RetrieveState>(&sortie.fs->mission))
                extra = rs->extra;
            if (extra > 0)
                ++withExtra;

            const int expected = ESSENCE + FLOOR + extra;
            const std::string closing = "Tower record: floor " + std::to_string(FLOOR)
                                        + "  |  Essence: " + std::to_string(expected) + "\n";
            const bool arrived = state.highestFloor == FLOOR && state.essence == expected;
            const bool said = told.str().find("=== Floor taken ===") != std::string::npos
                              && told.str().find(closing) != std::string::npos;
            if (!arrived || !said)
            {
                if (wrong == 0)
                    std::cout << names[t] << " seed " << seed << ": record " << state.highestFloor << " (expected "
                              << FLOOR << "), essence " << state.essence << " (expected " << expected
                              << "), closing lines " << (said ? "right" : "wrong") << std::endl;
                ++wrong;
            }
        }
        std::cout << names[t] << ": " << reached << " of " << SEEDS << " taken with nobody back" << std::endl;
        if (reached == 0)
            ++unreached;
    }
    std::cout << withExtra << " of those Retrieves with extra essence; " << wrong << " wrong in all" << std::endl;

    if (unreached > 0 || withExtra == 0)
    {
        std::cout << "FAIL: a mission never took the floor with nobody back, or no Retrieve did with extra; "
                  << "the case is not exercised" << std::endl;
        return 1;
    }
    if (wrong > 0)
    {
        std::cout << "FAIL" << std::endl;
        return 1;
    }
    std::cout << "PASS" << std::endl;
    return 0;
}
