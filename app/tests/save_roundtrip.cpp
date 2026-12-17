// Save format test. NOT part of the game build (tasks.json compiles main.cpp and src/*.cpp only); it
// writes its saves next to itself, never to app/save.txt. From the repo root, with build/ (ignored by
// git) as the scratch directory:
//
//   mkdir -p build/save_roundtrip
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/save_roundtrip.cpp app/src/*.cpp -o build/save_roundtrip/save_roundtrip
//   (cd build/save_roundtrip && ./save_roundtrip)
//
// Exit 0 and "PASS" is the pass.
//
// The rule: what the save says is fixed, whoever writes or reads each piece of it. save_midfloor
// compares two saves written by the same code, so a field that changed its name or its place on both
// sides would pass there and lose every save already on disk. Here the save is written by hand:
//   1. loaded and saved again, it comes back byte for byte;
//   2. damaged in one place, it fails with the same error it always has -- or, where the game has
//      always put up with the damage, it loads and is saved again as written below.
#include "SaveGame.h"

#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>

// Everything a unit and a grave can carry, and one of each carrying the least; a party at home and
// one mid-floor. The rng line is added by goodSave: 624 numbers are nothing to write by hand.
static const char *const BEFORE_RNG = R"(version 1
essence 41
lastSeen 5000
highestFloor 3
incursionCount 8
nextUnitId 9

[unit]
id 2
name Anselm Vey
race 4
level 3
xp 120
hp 37
maxHp 160
str 13
con 11
history Once a baker, from Low Harrow. They want to see the top.
hook They dream of Odile, and wake up counting steps
skills Brave,Greedy
injury One-Handed,3,0
injury Broken Ribs,2,3

[unit]
id 5
name Berta
race 1
level 1
xp 0
hp 100
maxHp 100
str 10
con 10
history None.

[death]
name Odile Marsh
floor 2
cause taken by an accident too strange to explain
turn 4
skills Alert,Curious

[death]
name Pell
floor 3
cause lost scouting the floor alone
turn 6

[floor]
n 2
type 1
difficulty 50
rounds 4

[report]
n 4
scout Pell
scoutId 3
sawObjective 1
sawDanger 0
bias -5
claimedType 2
claimedDifficulty 80
claimedRounds 0

[party]
name The Long Way
members 2

[party]
name Party 2
members 5

[camp]
slots 2

[sortie]
number 8
party 0
floor 2
departed 4000
seed 77
mission hold
round 3
failures 1
cause crushed, and by something patient
traitMod 8
lastLine the line buckles
)";

static const char *const AFTER_RNG = R"(chronicle
chronicle === Sortie 8: floor 2 ===
chronicle
chronicle   Round 1: the line holds.
)";

static std::string goodSave()
{
    std::mt19937 rng(77);
    rng.discard(9);
    std::ostringstream text;
    text << BEFORE_RNG << "rng " << rng << "\n" << AFTER_RNG;
    return text.str();
}

// Loads `save` and saves it again. Returns the new text, or what was thrown. The standard library
// words its own errors as it likes, so of those only the type counts.
static std::string roundTrip(const std::string &save)
{
    std::ofstream("roundtrip_in.txt") << save;
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
    try
    {
        if (!loadGame("roundtrip_in.txt", state, roster, barracks, camp))
            return "no save";
        saveGame("roundtrip_out.txt", state, roster, barracks, camp);
    }
    catch (const std::invalid_argument &)
    {
        return "invalid_argument";
    }
    catch (const std::out_of_range &)
    {
        return "out_of_range";
    }
    catch (const std::runtime_error &e)
    {
        return std::string("runtime_error: ") + e.what();
    }
    std::ifstream in("roundtrip_out.txt");
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// Replaces the only place where `from` appears. Throws if there is not exactly one, so a case that
// damages nothing cannot pass unseen.
static std::string replaceOnce(const std::string &text, const std::string &from, const std::string &to)
{
    const size_t at = text.find(from);
    if (at == std::string::npos || text.find(from, at + 1) != std::string::npos)
        throw std::logic_error("not exactly once in the save: " + from);
    std::string out = text;
    return out.replace(at, from.size(), to);
}

struct Broken
{
    std::string line;    // a line of the good save, with the newline before it
    std::string damaged; // what is there instead
    std::string error;   // what loading it must throw; empty if it must load
    std::string resaved; // if it loads, what is there after saving it again
};

// The first line where two texts part.
static std::string firstDifference(const std::string &expected, const std::string &got)
{
    std::istringstream a(expected), b(got);
    std::string la, lb;
    for (int n = 1;; ++n)
    {
        const bool ha = static_cast<bool>(std::getline(a, la));
        const bool hb = static_cast<bool>(std::getline(b, lb));
        if (!ha && !hb)
            return "only in how they end";
        if (ha != hb || la != lb)
            return "line " + std::to_string(n) + ", expected \"" + (ha ? la : "<end>") + "\", got \""
                + (hb ? lb : "<end>") + "\"";
    }
}

int main()
{
    const std::string good = goodSave();
    int failures = 0;

    std::cout << "1. loaded and saved again" << std::endl;
    const std::string again = roundTrip(good);
    if (again != good)
    {
        std::cout << "  FAIL: it changed at " << firstDifference(good, again) << std::endl;
        ++failures;
    }

    std::cout << "2. damaged" << std::endl;
    const std::vector<Broken> cases = {
        // Units.
        {"\nid 2",                  "\nid ",                    "invalid_argument", ""},
        {"\nrace 4",                "\nrace four",              "invalid_argument", ""},
        {"\nlevel 3",               "\nlevel x",                "invalid_argument", ""},
        {"\nxp 120",                "\nxp 99999999999999999999", "out_of_range", ""},
        {"\nhp 37",                 "\nhp -",                   "invalid_argument", ""},
        {"\nmaxHp 160",             "\nmaxHp x",                "invalid_argument", ""},
        {"\nstr 13",                "\nstr x",                  "invalid_argument", ""},
        {"\ncon 11",                "\ncon x",                  "invalid_argument", ""},
        {"\ninjury One-Handed,3,0", "\ninjury One-Handed,x,0",  "invalid_argument", ""},
        {"\ninjury One-Handed,3,0", "\ninjury One-Handed,3,x",  "invalid_argument", ""},
        {"\ninjury One-Handed,3,0", "\ninjury One-Handed,3",    "", ""},
        {"\nxp 120",                "",                         "", "\nxp 0"},
        {"\nstr 13",                "",                         "", "\nstr 10"},
        {"\nstr 13",                "\nstr 13 and then some",   "", "\nstr 13"},
        {"\nskills Brave,Greedy",   "\nskills Brave,Greedy,",   "", "\nskills Brave,Greedy"},
        {"\nskills Brave,Greedy",   "\nskills",                 "", ""},
        {"\nlevel 3",               "\nlevel 3\nturn 9\nluck 7", "", "\nlevel 3"},
        // Graves.
        {"\nturn 4",                "\nturn x",                 "invalid_argument", ""},
        {"\nturn 4",                "\nturn 99999999999999999999", "out_of_range", ""},
        {"\nfloor 2\ncause taken",  "\nfloor x\ncause taken",   "invalid_argument", ""},
        {"\nturn 4",                "",                         "", "\nturn 0"},
        {"\nturn 4",                "\nturn 4\nxp 9\nhook no",  "", "\nturn 4"},
        {"\nskills Alert,Curious",  "\nskills Alert,Curious,",  "", "\nskills Alert,Curious"},
        // The rest of the file.
        {"\ntype 1",                "\ntype 9",
         "runtime_error: Save file has an unknown objective type: 9", ""},
        {"\nnumber 8",              "\nnumber x",               "invalid_argument", ""},
        {"\nmission hold",          "\nmission dance",
         "runtime_error: Save file has an unknown mission: dance", ""},
        {"\nmission hold",          "",
         "runtime_error: Save file has floor state before its mission line: round", ""},
        {"\nrng ",                  "\nrng x",
         "runtime_error: Save file has an unreadable rng state", ""},
    };
    for (const Broken &c : cases)
    {
        const std::string expected = c.error.empty() ? replaceOnce(good, c.line, c.resaved) : c.error;
        const std::string got = roundTrip(replaceOnce(good, c.line, c.damaged));
        if (got != expected)
        {
            std::cout << "  FAIL: \"" << c.line.substr(1) << "\" turned into \""
                      << (c.damaged.empty() ? "" : c.damaged.substr(1)) << "\": "
                      << firstDifference(expected, got) << std::endl;
            ++failures;
        }
    }
    std::cout << "  " << cases.size() << " damaged saves" << std::endl;

    if (failures > 0)
    {
        std::cout << "FAIL (" << failures << ")" << std::endl;
        return 1;
    }
    std::cout << "PASS" << std::endl;
    return 0;
}
