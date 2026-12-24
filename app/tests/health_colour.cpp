// The colour of a unit's health. NOT part of the game build (tasks.json compiles main.cpp and
// src/*.cpp only); it builds its own world in memory and never reads or writes app/save.txt. From the
// repo root, with build/ (ignored by git) as the scratch directory:
//
//   mkdir -p build/health_colour
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/health_colour.cpp app/src/*.cpp -o build/health_colour/health_colour
//   (cd build/health_colour && ./health_colour)
//
// Exit 0 and "PASS" is the pass.
//
// The rule (Girquell, 2026-12-21): whole, no colour; down to half of the maximum, that half included,
// yellow; below it, red. Only "HP x/y" is painted, the number stays, and what follows goes back to the
// colour the line had: the role's on the roster, none anywhere else. For a unit in the tower, never:
// home does not know how it is, and a colour would say it.
//
// Every line is compared byte for byte, colour codes included, and written here with the codes
// themselves: a change of a constant in Utils.h, or a colour left open, shows. It calls only the
// printers, so it builds against the sources from before (0e6da71) and fails there on the text.
#include "Incursion.h"
#include "TrainingCamp.h"

#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

static const std::string RESET = "\x1b[0m";
static const std::string YELLOW = "\x1b[33m";
static const std::string RED = "\x1b[31m";
static const std::string CYAN = "\x1b[36m";
static const std::string MAGENTA = "\x1b[35m";
static const std::string BLUE = "\x1b[34m";

static int failures = 0;

static std::string visible(const std::string &text)
{
    std::string out;
    for (const char c : text)
        out += c == '\x1b' ? std::string("<ESC>") : std::string(1, c);
    return out;
}

static void check(bool ok, const std::string &what)
{
    if (!ok)
    {
        std::cout << "  FAIL: " << what << std::endl;
        ++failures;
    }
}

template <typename F>
static std::string captured(F fn)
{
    std::streambuf *old = std::cout.rdbuf();
    std::ostringstream sink;
    std::cout.rdbuf(sink.rdbuf());
    fn();
    std::cout.rdbuf(old);
    return sink.str();
}

// The line of `text` that contains `key`, which has to be in exactly one.
static std::string lineWith(const std::string &text, const std::string &key)
{
    std::istringstream in(text);
    std::string line, found;
    int times = 0;
    while (std::getline(in, line))
        if (line.find(key) != std::string::npos)
        {
            found = line;
            ++times;
        }
    check(times == 1, "\"" + key + "\" is in " + std::to_string(times) + " lines, not in one");
    return found;
}

static void same(const std::string &got, const std::string &want, const std::string &what)
{
    check(got == want, what + "\n    got  " + visible(got) + "\n    want " + visible(want));
}

struct Case
{
    int hp;
    int maxHp;
    std::string colour; // empty: none
};

// Each side of both thresholds, with an even maximum and an odd one, and the ends of the range.
static const std::vector<Case> CASES = {
    {100, 100, ""},     {99, 100, YELLOW}, {51, 100, YELLOW}, {50, 100, YELLOW}, {49, 100, RED}, {1, 100, RED},
    {101, 101, ""},     {51, 101, YELLOW}, {50, 101, RED},    {1, 1, ""},        {1, 2, YELLOW}, {1, 3, RED},
    {2000000000, 2000000000, ""}, {1999999999, 2000000000, YELLOW}, {999999999, 2000000000, RED}};

static std::string figure(const Case &c, const std::string &label = "HP ")
{
    return label + std::to_string(c.hp) + "/" + std::to_string(c.maxHp);
}

// The figure as it has to come out, on a line that goes on in `after`.
static std::string painted(const Case &c, const std::string &after, const std::string &label = "HP ")
{
    return c.colour.empty() ? figure(c, label) : c.colour + figure(c, label) + after;
}

static Unit makeUnit(int id, const Case &c)
{
    Unit unit(id);
    unit.setName("Hazel");
    unit.setRace(2);
    unit.setStats(Stats(c.hp, c.maxHp, 12, 11));
    return unit;
}

static void checkCase(const Case &c)
{
    const std::string name = std::to_string(c.hp) + "/" + std::to_string(c.maxHp) + ", ";
    const std::string head = "[7] Hazel (2*) - Lv 1 - ";
    const std::string tail = " - XP 0";
    Roster roster;
    roster.addUnit(makeUnit(7, c));

    // The roster: plain, and in each of the three roles.
    const auto rosterLine = [&](const std::map<int, std::string> &tags, const std::vector<int> &trainers,
                                const std::vector<int> &trainees, const std::vector<int> &away) {
        return lineWith(captured([&] { roster.printRoster(tags, trainers, trainees, away); }), "[7]");
    };
    same(rosterLine({}, {}, {}, {}), "  " + head + painted(c, RESET) + tail, name + "roster, no role");
    same(rosterLine({{7, "Party 1"}}, {}, {}, {}), CYAN + "  " + head + painted(c, CYAN) + tail + " [Party 1]" + RESET,
         name + "roster, in a party");
    same(rosterLine({}, {7}, {}, {}), MAGENTA + "  " + head + painted(c, MAGENTA) + tail + " [trainer]" + RESET,
         name + "roster, trainer");
    same(rosterLine({}, {}, {7}, {}), BLUE + "  " + head + painted(c, BLUE) + tail + " [trainee]" + RESET,
         name + "roster, trainee");
    same(rosterLine({{7, "Party 1"}}, {}, {}, {7}), CYAN + "  [7] Hazel (2*) [Party 1, in the tower]" + RESET,
         name + "roster, in the tower");

    // The party, at home and in the tower.
    Barracks barracks;
    barracks.assign(7, barracks.create("Party 1"), roster);
    const Team &team = barracks.at(0);
    same(lineWith(captured([&] { team.printTeam(roster, {}); }), "[7]"), "  " + head + painted(c, RESET) + tail,
         name + "party");
    same(lineWith(captured([&] { team.printTeam(roster, {7}); }), "[7]"), "  [7] Hazel (2*) [Party 1, in the tower]",
         name + "party in the tower");

    // The camp: a trainer, and a trainee under another.
    TrainingCamp trains;
    trains.addTrainer(7, roster);
    same(lineWith(captured([&] { trains.print(roster); }), "[7]"), "  " + head + painted(c, RESET) + tail,
         name + "camp, trainer");
    roster.addUnit(makeUnit(8, Case{100, 100, ""}));
    TrainingCamp learns;
    learns.addTrainer(8, roster);
    learns.assignTrainee(8, 7, roster);
    same(lineWith(captured([&] { learns.print(roster); }), "[7]"), "      " + head + painted(c, RESET) + tail,
         name + "camp, trainee");

    // The sheet: at home, and in the tower, where it is how they left and carries no colour at all.
    const std::string rest = "  |  STR 12  |  CON 11";
    const Unit &unit = roster.findUnitById(7);
    same(lineWith(captured([&] { unit.printUnit(false); }), "HP "), "  " + painted(c, RESET) + rest, name + "sheet");
    const std::string up = captured([&] { unit.printUnit(true); });
    same(lineWith(up, "HP "), "  " + figure(c) + rest, name + "sheet in the tower");
    check(up.find('\x1b') == std::string::npos, name + "sheet in the tower: there is a colour on it");

    same(lineWith(captured([&] { unit.getStats().printStats(); }), "Health: "), painted(c, RESET, "Health: "),
         name + "printStats");
}

// The sheet as the game asks for it: inspectUnits says who is in the tower, not the test.
static void checkInspect()
{
    Roster roster;
    Barracks barracks;
    roster.addUnit(makeUnit(7, Case{20, 100, RED}));
    roster.addUnit(makeUnit(8, Case{20, 100, RED}));
    barracks.assign(7, barracks.create("Party 1"), roster);
    GameState state;
    Sortie sortie;
    sortie.partyIndex = 0;
    state.sorties.push_back(sortie);

    const auto inspected = [&](const std::string &answers) {
        std::istringstream in(answers);
        std::streambuf *old = std::cin.rdbuf(in.rdbuf());
        const std::string out = captured([&] { inspectUnits(roster, state, barracks); });
        std::cin.rdbuf(old);
        return out;
    };
    same(lineWith(inspected("7\n0\n"), "HP "), "  HP 20/100  |  STR 12  |  CON 11", "inspect, in the tower");
    same(lineWith(inspected("8\n0\n"), "HP "), "  " + RED + "HP 20/100" + RESET + "  |  STR 12  |  CON 11",
         "inspect, at home");
}

int main()
{
    for (const Case &c : CASES)
        checkCase(c);
    checkInspect();

    if (failures > 0)
    {
        std::cout << "FAIL (" << failures << ")" << std::endl;
        return 1;
    }
    std::cout << "  " << CASES.size() << " healths checked" << std::endl;
    std::cout << "PASS" << std::endl;
    return 0;
}
