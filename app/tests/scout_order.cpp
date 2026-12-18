// A scout mission draws the same with the floor rolled first (#19). NOT part of the game build (tasks.json
// compiles main.cpp and src/*.cpp only). It never touches save.txt: what it writes goes under
// scout_order_work/, in the folder it runs from. From the repo root, with build/ (ignored by git) as the
// scratch directory:
//
//   mkdir -p build/scout_order
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/scout_order.cpp app/src/*.cpp -o build/scout_order/scout_order
//   (cd build/scout_order && ./scout_order)
//
// Exit 0 and "PASS" is the pass.
//
// The rule: main.cpp rolls the next floor's objective with objectiveFor, and saves, before it calls
// runScoutMission, so that the scout's read of the odds is never shown for a floor that is not on disk
// (decided by Girquell, 2026-12-18). That must not change a single draw: the scout has to live or die,
// be wounded and report exactly as when runScoutMission rolled the floor itself. equivalence.sh does
// not reach main.cpp, so this plays both ways from the same seed, over a grid of scouts and towers, and
// compares everything: what was printed, the save each leaves behind, byte for byte, and the rng's next
// draw.
//
// The grid: 40 seeds x 3 scouts (strong and Alert, average, weak and Boaster) x 3 towers (nothing
// climbed; floor 3 climbed; floor 3 climbed and floor 4 already rolled, so neither way draws for it) x
// both answers (go, and stay). Counted: missions where the scout died, and where they came back.
// Either at 0 fails the run: the grid did not reach that case.
#include "Incursion.h"
#include "SaveGame.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

static int failures = 0;

static void check(bool ok, const std::string &what)
{
    if (!ok)
    {
        if (failures < 10)
            std::cout << "  FAIL: " << what << std::endl;
        ++failures;
    }
}

static const std::string DIR = "scout_order_work/";

struct World
{
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
};

static Unit makeScout(int kind)
{
    Unit unit(1);
    unit.setName("Scout");
    if (kind == 0)
    {
        unit.setStats(Stats(120, 120, 30, 30));
        unit.addSkill("Alert");
    }
    else if (kind == 1)
    {
        unit.setStats(Stats(60, 100, 12, 12));
        unit.addSkill("Brave");
    }
    else
    {
        unit.setStats(Stats(30, 100, 6, 6));
        unit.addSkill("Boaster");
    }
    return unit;
}

static World makeWorld(int scout, int tower, unsigned seed)
{
    World w;
    w.roster.addUnit(makeScout(scout));
    w.state.nextUnitId = 2;
    if (tower >= 1)
        w.state.highestFloor = 3;
    if (tower == 2)
    {
        std::mt19937 other(seed + 1000);
        w.state.floorObjectives[4] = makeObjective(4, other);
    }
    return w;
}

static std::string readAll(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

struct Outcome
{
    std::string printed, save;
    unsigned nextDraw = 0;
    bool died = false;
};

// One mission, from `seed`, answering `answer`; the floor rolled first if `rollFirst`, as main.cpp does.
static Outcome play(int scout, int tower, unsigned seed, const std::string &answer, bool rollFirst)
{
    World w = makeWorld(scout, tower, seed);
    std::vector<Postings::Moved> moved;
    Postings postings = Postings::fromSave(std::move(w.barracks), std::move(w.camp), w.state, moved);
    std::mt19937 rng(seed);

    std::istringstream input(answer + "\n");
    std::ostringstream output;
    std::streambuf *oldIn = std::cin.rdbuf(input.rdbuf());
    std::streambuf *oldOut = std::cout.rdbuf(output.rdbuf());
    if (rollFirst)
        objectiveFor(w.state.highestFloor + 1, w.state, rng);
    runScoutMission(1, postings, w.roster, w.state, rng);
    std::cin.rdbuf(oldIn);
    std::cin.clear();
    std::cout.rdbuf(oldOut);

    Outcome o;
    o.printed = output.str();
    const std::string path = DIR + (rollFirst ? "first.txt" : "inside.txt");
    saveGame(path, w.state, w.roster, postings.barracks(), postings.camp());
    o.save = readAll(path);
    o.nextDraw = rng();
    o.died = !w.roster.contains(1);
    return o;
}

int main()
{
    std::filesystem::create_directories(DIR);
    int died = 0, back = 0, cases = 0;
    for (unsigned seed = 1; seed <= 40; ++seed)
        for (int scout = 0; scout < 3; ++scout)
            for (int tower = 0; tower < 3; ++tower)
                for (const std::string answer : {"1", "2"})
                {
                    const Outcome inside = play(scout, tower, seed, answer, false);
                    const Outcome first = play(scout, tower, seed, answer, true);
                    const std::string what = "seed " + std::to_string(seed) + ", scout " + std::to_string(scout)
                                             + ", tower " + std::to_string(tower) + ", answer " + answer;
                    check(inside.printed.find("Send them up to floor") != std::string::npos,
                          what + ": the mission never asked; the comparison means nothing");
                    check(first.printed == inside.printed, what + ": printed something else");
                    check(first.save == inside.save, what + ": left another save");
                    check(first.nextDraw == inside.nextDraw, what + ": left the rng elsewhere");
                    ++cases;
                    if (answer == "1")
                        (inside.died ? died : back)++;
                }
    std::cout << cases << " missions: " << died << " died, " << back << " came back" << std::endl;
    check(died > 0, "no scout died: the grid does not reach that case");
    check(back > 0, "no scout came back: the grid does not reach that case");

    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures == 0 ? 0 : 1;
}
