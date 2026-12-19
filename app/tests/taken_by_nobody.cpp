// Floor taken, nobody back. NOT part of the game build (tasks.json compiles main.cpp and src/*.cpp
// only); it builds its own world in memory and writes its saves under taken_by_nobody_work/, in the
// folder it runs from -- never app/save.txt. From the repo root, with build/ (ignored by git) as the
// scratch directory:
//
//   mkdir -p build/taken_by_nobody && cp -r app/resources build/taken_by_nobody/
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/taken_by_nobody.cpp app/src/*.cpp -o build/taken_by_nobody/taken_by_nobody
//   (cd build/taken_by_nobody && ./taken_by_nobody)
//
// Exit 0 and "PASS" is the pass.
//
// The rule (question 4 of the 2026-12-16 debate, agreed by the five roles on 2026-12-18 and confirmed
// by Girquell on 2026-12-19): if the party takes the floor and then the way out takes the last of them,
// the record still rises, but what the floor paid them -- its essence, and whatever extra a Retrieve
// had found -- stays up there: home's essence does not move, and the return says so, after the result
// and before the tower's own line:
//
//   === Floor taken ===
//   Tower record: floor 5  |  Essence: 100
//   What the floor paid them stays up there, with them.
//   No one came back to tell it. The tower remembers.
//
// With somebody back the essence comes home as always, and the line is not said. A floor lost carries
// no essence at all (the floor pays only once it is taken), so the line is never said there either. A
// sortie saved after the floor was taken and before the news arrived (version 4, result cleared) is
// held to the same rule once it is loaded and comes home. Its counterpart is retrieve_wipe.cpp: dying
// BEFORE the floor is done loses it.
//
// All of it is played twice: once on a floor above the record, and once on a floor already in it
// (QA, #27: "Start from floor?" lets the player send them back up one). The record cannot rise
// there, and that changes nothing else: the essence still stays up there and the line is still said.
//
// The setup makes the case common: one unit, far too strong for the floor and on 1 HP, so any
// incident on the way out kills them. They are Greedy, so a Retrieve stays for more. Somebody else
// is at home, first on the roster. Every mission must reach the case, and some Retrieve must reach
// it with extra essence; and somebody must come back from a taken floor too, or this proves nothing.
#include "Incursion.h"
#include "SaveGame.h"

#include <filesystem>
#include <iostream>
#include <sstream>

static const std::string STAYS = "What the floor paid them stays up there, with them.\n";
static const std::string DIR = "taken_by_nobody_work/";

// What returnSortie prints, with cout captured.
static std::string told(const Sortie &sortie, bool cleared, Team &team, Roster &roster, GameState &state)
{
    std::streambuf *old = std::cout.rdbuf();
    std::ostringstream out;
    std::cout.rdbuf(out.rdbuf());
    returnSortie(sortie, cleared, team, roster, state);
    std::cout.rdbuf(old);
    return out.str();
}

int main()
{
    std::filesystem::create_directories(DIR);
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
    int takenBack = 0;
    int reloaded = 0;
    for (bool climbed : {false, true})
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
            state.highestFloor = climbed ? FLOOR : FLOOR - 1;
            state.lastSeen = 1000;
            state.incursionCount = 1;
            const bool counted = types[t] == ObjectiveType::Hold || types[t] == ObjectiveType::Rescue;
            state.floorObjectives[FLOOR] = Objective{types[t], 60, counted ? 3 : 0};
            Sortie sortie;
            sortie.number = 1;
            sortie.partyIndex = party;
            sortie.floor = FLOOR;
            sortie.estimate = 180;
            sortie.seed = seed;

            StepResult result;
            do
            {
                result = advanceSortie(sortie, barracks.at(party), roster, state, encounters, injuries);
            } while (result == StepResult::Ongoing);
            const bool cleared = result == StepResult::Cleared;
            const bool nobody = sortie.climbers.empty();

            // Saved with the floor taken and the news not yet home, the first time each mission gets
            // there: loaded again, the same sortie must come home under the same rule.
            std::optional<std::string> fromSave;
            int essenceFromSave = -1, recordFromSave = -1;
            if (cleared && nobody && reached == 0 && !climbed)
            {
                GameState waiting = state;
                waiting.sorties = {sortie};
                const std::string path = DIR + names[t] + ".txt";
                saveGame(path, waiting, roster, barracks, TrainingCamp());
                GameState loaded;
                Roster roster2;
                Barracks barracks2;
                TrainingCamp camp2;
                if (loadGame(path, loaded, roster2, barracks2, camp2) && loaded.sorties.size() == 1
                    && loaded.sorties[0].essence == sortie.essence && loaded.sorties[0].result == StepResult::Cleared)
                {
                    const Sortie back = loaded.sorties[0];
                    loaded.sorties.clear(); // as catchUp does before it plays the return
                    fromSave = told(back, true, barracks2.at(back.partyIndex), roster2, loaded);
                    essenceFromSave = loaded.essence;
                    recordFromSave = loaded.highestFloor;
                    ++reloaded;
                }
                else
                {
                    std::cout << names[t] << " seed " << seed << ": the saved sortie does not load as it was"
                              << std::endl;
                    ++wrong;
                }
            }

            const std::string said = told(sortie, cleared, barracks.at(party), roster, state);

            // Asked only once the party is back: what matters is what reaches home, not when.
            if (!cleared)
            {
                // A floor lost pays nothing, so there is nothing to leave up there and nothing to say.
                if (sortie.essence != 0 || state.essence != ESSENCE || said.find(STAYS) != std::string::npos)
                {
                    if (wrong == 0)
                        std::cout << names[t] << " seed " << seed << ": lost, with " << sortie.essence
                                  << " essence carried, home at " << state.essence << std::endl;
                    ++wrong;
                }
                continue;
            }

            int extra = 0;
            if (const RetrieveState *rs = std::get_if<RetrieveState>(&sortie.fs->mission))
                extra = rs->extra;

            if (!nobody)
            {
                // Somebody carried it down: it all comes home, and the line is not said.
                ++takenBack;
                if (state.essence != ESSENCE + FLOOR + extra || said.find(STAYS) != std::string::npos)
                {
                    if (wrong == 0)
                        std::cout << names[t] << " seed " << seed << ": taken with somebody back, essence "
                                  << state.essence << " (expected " << ESSENCE + FLOOR + extra << ")" << std::endl;
                    ++wrong;
                }
                continue;
            }
            ++reached;
            if (extra > 0)
                ++withExtra;

            const std::string closing = "=== Floor taken ===\nTower record: floor " + std::to_string(FLOOR)
                                        + "  |  Essence: " + std::to_string(ESSENCE) + "\n" + STAYS
                                        + "No one came back to tell it. The tower remembers.\n";
            const bool arrived = state.highestFloor == FLOOR && state.essence == ESSENCE
                                 && sortie.essence == FLOOR + extra;
            const bool ends = said.size() >= closing.size()
                              && said.compare(said.size() - closing.size(), closing.size(), closing) == 0;
            const bool savedToo = !fromSave || (*fromSave == said && essenceFromSave == ESSENCE
                                                && recordFromSave == FLOOR);
            if (!arrived || !ends || !savedToo)
            {
                if (wrong == 0)
                    std::cout << names[t] << (climbed ? " (climbed)" : "") << " seed " << seed << ": record "
                              << state.highestFloor << " (expected "
                              << FLOOR << "), essence " << state.essence << " (expected " << ESSENCE
                              << "), closing lines " << (ends ? "right" : "wrong") << ", from the save "
                              << (savedToo ? "the same" : "different") << std::endl;
                ++wrong;
            }
        }
        std::cout << names[t] << (climbed ? ", on a floor already climbed" : "") << ": " << reached << " of "
                  << SEEDS << " taken with nobody back" << std::endl;
        if (reached == 0)
            ++unreached;
    }
    std::cout << withExtra << " of those Retrieves with extra essence; " << takenBack
              << " taken with somebody back; " << reloaded << " loaded from a save; " << wrong << " wrong in all"
              << std::endl;

    if (unreached > 0 || withExtra == 0 || takenBack == 0 || reloaded != 4)
    {
        std::cout << "FAIL: a mission never took the floor with nobody back, no Retrieve did with extra, "
                  << "nobody came back from a taken floor, or a mission's case was not saved and loaded; "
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
