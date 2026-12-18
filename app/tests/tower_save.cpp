// The tower submenu saves at the end of every round (decided by Girquell, 2026-12-17). NOT part of the
// game build (tasks.json compiles main.cpp and src/*.cpp only). It plays the game's own main() with the
// keyboard replaced, so it runs where it is started and writes save.txt and sessions/ there: it refuses
// to start unless the working directory is under a folder called build. From the repo root, with build/
// (ignored by git) as the scratch directory:
//
//   mkdir -p build/tower_save && cp -r app/resources build/tower_save/
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/tower_save.cpp app/src/*.cpp -o build/tower_save/tower_save
//   (cd build/tower_save && ./tower_save)
//
// Exit 0 and "PASS" is the pass.
//
// The bug: the game saved only at the end of each round of the main menu, so whatever happened inside
// the tower submenu reached the disk only once the player left it. Close the window there, after
// sending a party or losing a scout, and the next run had the party at home and the scout alive.
//
// Each scenario writes a known save, plays main() on it with the keys below, and stops the input at the
// tower submenu, the way closing the window does: readChoice throws at the end of the input and main()
// ends with "Fatal error". The save on disk must already hold what happened:
//   1. party -- 4 (the tower), 1 (send a party), 1 (Party 1), 1 (send them in): the sortie is in it.
//   2. scout -- 4, 2 (send a scout), 3 (Corvin, 5 HP), 1 (yes): no scout under 10 HP comes back, the
//               wound alone kills them, so Corvin is off the roster and in the Necropolis.
// It also checks that the keys did what they were meant to and that the main menu was shown only once:
// the save cannot have come from leaving the submenu.
//
// It includes main.cpp itself, with main renamed, because what it tests is main.cpp's wiring. That is
// why it builds against the sources from before the change and fails there on the save, not on the build.
#include "Barracks.h"
#include "GameState.h"
#include "Generator.h"
#include "Incursion.h"
#include "Injury.h"
#include "Logger.h"
#include "Necropolis.h"
#include "Postings.h"
#include "Roster.h"
#include "SaveGame.h"
#include "Sortie.h"
#include "Team.h"
#include "TrainingCamp.h"
#include "Unit.h"
#include "Utils.h"

#include <ctime>
#include <filesystem>
#include <iostream>
#include <sstream>
#include <string>

// Everything main.cpp includes is already in, so the rename below reaches only main.cpp's own main().
#define main gameMain
#include "../main.cpp"
#undef main

static int failures = 0;

static void check(bool ok, const std::string &what)
{
    if (!ok)
    {
        std::cout << "  FAIL: " << what << std::endl;
        ++failures;
    }
}

static int count(const std::string &text, const std::string &what)
{
    int n = 0;
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + what.size()))
        ++n;
    return n;
}

static Unit makeUnit(int id, const std::string &name, int hp)
{
    Unit unit(id);
    unit.setName(name);
    unit.setStats(Stats(hp, 100, 10, 10));
    unit.addSkill("Brave");
    return unit;
}

// The save every scenario starts from: Anselm and Brannoc in Party 1, Corvin in no party with 5 HP, no
// sortie, nothing climbed.
static void writeStart()
{
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
    roster.addUnit(makeUnit(1, "Anselm", 100));
    roster.addUnit(makeUnit(2, "Brannoc", 100));
    roster.addUnit(makeUnit(3, "Corvin", 5));
    state.nextUnitId = 4;
    const int party = barracks.create("Party 1");
    barracks.assign(1, party, roster);
    barracks.assign(2, party, roster);
    saveGame("save.txt", state, roster, barracks, camp);
}

// Plays main() from the start save with `keys` as the whole of the keyboard, and returns what it printed.
static std::string play(const std::string &keys)
{
    writeStart();
    std::istringstream input(keys);
    std::ostringstream output;
    std::streambuf *oldIn = std::cin.rdbuf(input.rdbuf());
    std::streambuf *oldOut = std::cout.rdbuf(output.rdbuf());
    std::cin.clear();
    gameMain();
    std::cin.rdbuf(oldIn);
    std::cin.clear();
    std::cout.rdbuf(oldOut);
    return output.str();
}

struct Loaded
{
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
};

static void endedInTheTower(const std::string &out, const std::string &scenario)
{
    check(count(out, "Fatal error: Input stream is closed.") == 1,
          scenario + ": the input did not run out where it was meant to");
    check(count(out, "  9. Exit") == 1, scenario + ": the main menu came back, so the submenu was left");
    check(count(out, "=== The Tower ===") == 2, scenario + ": the tower submenu was not shown twice");
}

static void party()
{
    const std::string out = play("4\n1\n1\n1\n");
    endedInTheTower(out, "party");
    check(count(out, "Party 1 sets out. Sortie 1.") == 1, "party: Party 1 did not set out");

    Loaded saved;
    loadGame("save.txt", saved.state, saved.roster, saved.barracks, saved.camp);
    check(saved.state.sorties.size() == 1, "party: the save holds " + std::to_string(saved.state.sorties.size())
                                               + " sorties, not the one sent");
    if (saved.state.sorties.size() == 1)
    {
        check(saved.state.sorties[0].partyIndex == 0, "party: the sortie in the save is not Party 1's");
        check(saved.state.sorties[0].number == 1, "party: the sortie in the save is not number 1");
    }
    check(saved.state.incursionCount == 1, "party: the save's incursionCount is "
                                               + std::to_string(saved.state.incursionCount) + ", not 1");
}

static void scout()
{
    const std::string out = play("4\n2\n3\n1\n");
    endedInTheTower(out, "scout");
    check(count(out, "Corvin goes up to floor 1 and does not come back.") == 1, "scout: Corvin did not die");

    Loaded saved;
    loadGame("save.txt", saved.state, saved.roster, saved.barracks, saved.camp);
    check(!saved.roster.contains(3), "scout: Corvin is still on the roster in the save");
    check(saved.roster.size() == 2, "scout: the save's roster holds " + std::to_string(saved.roster.size())
                                        + " units, not 2");
    const std::vector<DeathRecord> &graves = saved.state.necropolis.records();
    check(graves.size() == 1 && graves[0].name == "Corvin", "scout: Corvin's grave is not in the save");
}

int main()
{
    // main() reads and writes save.txt where it runs. Under build/ that is a scratch copy; anywhere
    // else it could be somebody's game.
    const std::filesystem::path here = std::filesystem::current_path();
    bool underBuild = false;
    for (const std::filesystem::path &part : here)
        underBuild = underBuild || part == "build";
    if (!underBuild)
    {
        std::cout << "Refusing to run in " << here.string()
                  << ": it writes save.txt where it runs. Run it from a folder under build/." << std::endl;
        return 2;
    }
    if (!std::filesystem::exists("resources/encounters.txt"))
    {
        std::cout << "No resources/ here: copy app/resources next to the binary first." << std::endl;
        return 2;
    }
    std::filesystem::create_directories("sessions");

    party();
    scout();

    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures == 0 ? 0 : 1;
}
