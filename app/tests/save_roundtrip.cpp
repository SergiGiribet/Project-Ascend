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
// Two saves go through both: one with a sortie on its floor carrying the least it can, a [climber],
// and one with a sortie that carries more -- essence (so its floor is taken: a floor pays only in the
// call that takes it, and a save with essence on a floor not taken refuses), a [climber] and two
// [fallen], in an order that
// is neither the party's nor the roster's -- between two sorties sent and not entered. The
// one before it is what the loader can wrongly give the blocks to: when they are read it is already
// in the list, so blocks given to the first sortie instead of the last come back under the wrong
// [sortie]. The one after it is what the writer can wrongly put them under, if it wrote them all at
// the end.
//
// Version 5 (6c-4) keeps where rest was counted to, "rested", after the clock. A version 5 save without
// it refuses, and so does one from before it with it; so does rested before 0, after the clock, or
// after an event still pending -- a call owed by a sortie going (nextCallAt) or the return of one over
// (returnAt) -- with the event AT rested loading: resting to where rest already is does nothing. Every
// version refuses a [unit] or a [climber] whose hp is below 1 or above its maxHp: the game never wrote
// one, and with hp above the maximum the cap of rest would take health away without a word.
//   4. older  -- saves from before version 5, with a sortie out, count rest from the nearest event still
//                pending, no later than the clock: Girquell's own game (version 1, a sortie on its way
//                up, copied by hand on 2026-12-20 and the file itself untouched) loads with rested at its
//                clock; version 2 the same; version 3 at its clock or a call owed before it; version 4
//                at the call owed, or the return, before the clock. Saved again, each is version 5 with
//                that rested.
#include "Incursion.h"
#include "SaveGame.h"

#include <fstream>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>

// Everything a unit and a grave can carry, and one of each carrying the least; a party at home and
// one mid-floor, carrying its one member. The rng line is added by goodSave: 624 numbers are nothing to write by hand.
static const char *const BEFORE_RNG = R"(version 5
essence 41
lastSeen 5000
clock 5000
rested 4500
scale 1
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
party 1
floor 2
departed 4000
estimate 120
played 3
result ongoing
seed 77
essence 0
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

[climber]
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

[end]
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

// A party of three on its floor: Anselm still up there, worse for it, and Cass and Dov fallen, Dov
// first. At home the roster still has all three as they left. Berta's party and Eda's each have a
// sortie of their own that has not entered yet, one written before the carrying sortie and one after.
// The rng line goes in between, as in goodSave.
static const char *const CARRYING_BEFORE_RNG = R"(version 5
essence 41
lastSeen 5000
clock 5000
rested 4100
scale 1
highestFloor 3
incursionCount 10
nextUnitId 9

[unit]
id 2
name Anselm Vey
race 4
level 2
xp 30
hp 160
maxHp 160
str 16
con 14
history Once a baker, from Low Harrow. They want to see the top.
hook They dream of Odile, and wake up counting steps
skills Reckless,Greedy
injury One-Handed,3,0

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

[unit]
id 6
name Cass
race 2
level 1
xp 50
hp 80
maxHp 100
str 11
con 9
history None.
skills Boaster

[unit]
id 7
name Dov
race 3
level 1
xp 0
hp 100
maxHp 100
str 10
con 10
history None.

[unit]
id 8
name Eda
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

[floor]
n 2
type 1
difficulty 50
rounds 4

[party]
name The Long Way
members 2,6,7

[party]
name Party 2
members 5

[party]
name Party 3
members 8

[camp]
slots 1

[sortie]
number 10
party 2
floor 1
departed 4200
estimate 90
played 0
result ongoing
seed 79

[sortie]
number 8
party 0
floor 2
departed 4000
estimate 120
played 5
result cleared
seed 77
essence 7
mission hold
round 5
failures 2
cause crushed, and by something patient
traitMod 0
lastLine the line buckles
)";

static const char *const CARRYING_AFTER_RNG = R"(chronicle
chronicle === Sortie 8: floor 2 ===
chronicle   Dov falls on floor 2.

[climber]
id 2
name Anselm Vey
race 4
level 3
xp 12
hp 9
maxHp 170
str 15
con 12
history Once a baker, from Low Harrow. They want to see the top.
hook They dream of Odile, and wake up counting steps
skills Greedy,Alert
injury One-Handed,3,0
injury Broken Ribs,2,3

[fallen]
id 7
name Dov
floor 2
cause crushed, and by something patient
turn 8

[fallen]
id 6
name Cass
floor 2
cause crushed, and by something patient
turn 8
skills Alert

[sortie]
number 9
party 1
floor 1
departed 4500
estimate 90
played 0
result ongoing
seed 78

[end]
)";

static std::string carryingSave()
{
    std::mt19937 rng(77);
    rng.discard(14);
    std::ostringstream text;
    text << CARRYING_BEFORE_RNG << "rng " << rng << "\n" << CARRYING_AFTER_RNG;
    return text.str();
}

// Girquell's own game, app/save.txt byte for byte as it was on disk on 2026-12-20 (last written
// 2026-12-19): version 1, and Party 1 -- all five of the roster -- on its way up to floor 2. Copied by
// hand; the file itself is never read or written by any test.
static const char *const REAL_OUT = R"(version 1
essence 6
lastSeen 1797694164
highestFloor 1
incursionCount 1
nextUnitId 6

[unit]
id 1
name Bronwyn Harrowgate
race 3
level 1
xp 10
hp 140
maxHp 140
str 14
con 14
history Years spent as a Deserter in Mistwood shaped them. They chase a legend heard by the fireside.
skills Loyal

[unit]
id 2
name Cordelia Fenwright
race 1
level 1
xp 10
hp 100
maxHp 100
str 10
con 10
history Exiled from Eldenholt, they survived as a Poacher. They swore an oath they no longer believe in.
skills Brave,Boaster

[unit]
id 3
name Vespera Rookwood
race 3
level 1
xp 10
hp 140
maxHp 140
str 14
con 14
history Exiled from Lionkeep, they survived as a Poacher. They swore an oath they no longer believe in.
skills Superstitious

[unit]
id 4
name Sable Caldercott
race 2
level 1
xp 10
hp 120
maxHp 120
str 12
con 12
history A Knight from Lionkeep, or so they claim. They fled a debt that can never be repaid.
skills Stubborn

[unit]
id 5
name Maren Wraythorn
race 5
level 1
xp 10
hp 180
maxHp 180
str 18
con 18
history The Herbalist from Hollowfen nobody talks about. They dream of buying back the land they lost.
skills Greedy,Superstitious

[floor]
n 1
type 2
difficulty 38
rounds 0

[floor]
n 2
type 0
difficulty 30
rounds 0

[party]
name Party 1
members 1,2,3,4,5

[camp]
slots 1

[sortie]
party 0
floor 2
departed 1797694187
seed 2465565835
)";

// `text` without the [sortie] blocks of those numbers: each runs from its line to the blank line after
// it, and none of them carries [climber] or [fallen] blocks.
static std::string withoutSorties(std::string text, const std::vector<int> &numbers)
{
    for (int n : numbers)
    {
        const size_t at = text.find("[sortie]\nnumber " + std::to_string(n) + "\n");
        const size_t end = text.find("\n\n", at);
        if (at == std::string::npos || end == std::string::npos)
            throw std::logic_error("no sortie " + std::to_string(n) + " in the save");
        text.erase(at, end + 2 - at);
    }
    return text;
}

// The same save as a build from before rest was kept would have written it: version 4, no rested.
static std::string asVersion4(const std::string &text, const std::string &rested)
{
    return replaceOnce(replaceOnce(text, "version 5\n", "version 4\n"), "\nrested " + rested + "\n", "\n");
}

// Loads `text` and checks where rest was counted to, and that saved again it is version 5 and says so.
static int restedAt(const std::string &name, const std::string &text, long long expected)
{
    std::ofstream("older_in.txt", std::ios::binary | std::ios::trunc) << text;
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
    try
    {
        loadGame("older_in.txt", state, roster, barracks, camp);
        saveGame("older_out.txt", state, roster, barracks, camp);
    }
    catch (const std::exception &e)
    {
        std::cout << "  FAIL: " << name << " does not load: " << e.what() << std::endl;
        return 1;
    }
    std::ifstream in("older_out.txt");
    std::ostringstream again;
    again << in.rdbuf();
    int failures = 0;
    if (state.rested != expected)
    {
        std::cout << "  FAIL: " << name << " loads with rested " << state.rested << ", not " << expected
                  << " (clock " << state.clock << ")" << std::endl;
        ++failures;
    }
    const std::string header = "version 5\n";
    const std::string line = "\nclock " + std::to_string(state.clock) + "\nrested " + std::to_string(expected) + "\n";
    if (again.str().compare(0, header.size(), header) != 0 || again.str().find(line) == std::string::npos)
    {
        std::cout << "  FAIL: " << name << " saved again is not version 5 with rested after the clock" << std::endl;
        ++failures;
    }
    return failures;
}

static int older(const std::string &good, const std::string &carrying, const std::string &overAlone)
{
    int failures = 0;
    const long long departed = 1797694187;     // Girquell's sortie, and his clock: lastSeen is 23 s before it

    // Versions 1 and 2: the clock is the latest of lastSeen and the departures, and a sortie not
    // entered owes its first call half an hour after it left -- always after the clock.
    failures += restedAt("Girquell's game (version 1)", REAL_OUT, departed);
    failures += restedAt("version 2", replaceOnce(REAL_OUT, "version 1\n", "version 2\n") + "\n[end]\n", departed);

    // Version 3: the game clock is its own, so the clock can be past the first call owed.
    const std::string v3 = replaceOnce(replaceOnce(replaceOnce(REAL_OUT, "version 1\n", "version 3\n"),
                                                   "\nlastSeen 1797694164\n", "\nlastSeen 1797694164\nclock CLOCK\nscale 1\n"),
                                       "\nseed 2465565835", "\nestimate 180\nseed 2465565835") + "\n[end]\n";
    failures += restedAt("version 3, the clock before the first call",
                         replaceOnce(v3, "CLOCK", std::to_string(departed + 100)), departed + 100);
    failures += restedAt("version 3, the first call before the clock",
                         replaceOnce(v3, "CLOCK", std::to_string(departed + 5000)), departed + 1800);

    // Version 4: sortie 8 going on its floor owes its next call at 11200; in the carrying save sortie 10
    // owes its first at 6000, sortie 9 at 6300, and sortie 8, over, is back at 15400.
    failures += restedAt("version 4, the clock first", asVersion4(good, "4500"), 5000);
    failures += restedAt("version 4, a call owed first",
                         replaceOnce(asVersion4(good, "4500"), "\nclock 5000\n", "\nclock 11500\n"), 11200);
    failures += restedAt("version 4, the nearest of three",
                         replaceOnce(asVersion4(carrying, "4100"), "\nclock 5000\n", "\nclock 6100\n"), 6000);
    failures += restedAt("version 4, a return first",
                         replaceOnce(asVersion4(overAlone, "4100"), "\nclock 5000\n", "\nclock 16000\n"), 15400);

    // A save from before version 5 with rested: the game never wrote one.
    const std::string withRested = replaceOnce(REAL_OUT, "\nhighestFloor", "\nrested 5\nhighestFloor");
    const std::string got = roundTrip(withRested);
    if (got != "runtime_error: Save file is version 1 and has rested")
    {
        std::cout << "  FAIL: a version 1 save with rested gives \"" << got.substr(0, 120) << "\"" << std::endl;
        ++failures;
    }
    return failures;
}

static int runDamaged(const std::string &good, const std::vector<Broken> &cases)
{
    int failures = 0;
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
    return failures;
}

int main()
{
    const std::string good = goodSave();
    const std::string carrying = carryingSave();
    int failures = 0;

    std::cout << "1. loaded and saved again" << std::endl;
    const std::string again = roundTrip(good);
    if (again != good)
    {
        std::cout << "  FAIL: it changed at " << firstDifference(good, again) << std::endl;
        ++failures;
    }
    const std::string carriedAgain = roundTrip(carrying);
    if (carriedAgain != carrying)
    {
        std::cout << "  FAIL: the sortie carrying its party changed at "
                  << firstDifference(carrying, carriedAgain) << std::endl;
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
        // The game clock (6c-3a).
        {"\nclock 5000",            "\nclock x",               "invalid_argument", ""},
        {"\nclock 5000",            "",
         "runtime_error: Save file has no clock", ""},
        {"\nscale 1",               "",
         "runtime_error: Save file has no scale", ""},
        {"\nscale 1",               "\nscale 0",
         "runtime_error: Save file has a scale out of range: 0", ""},
        {"\nclock 5000",            "\nclock 3999",
         "runtime_error: Save file has sortie 8 leaving at 4000, outside the clock: 3999", ""},
        {"\nestimate 120",          "",
         "runtime_error: Save file has sortie 8 without its estimate", ""},
        {"\nestimate 120",          "\nestimate -1",
         "runtime_error: Save file has sortie 8 with an estimate that is not above 0: -1", ""},
        {"\nestimate 120",          "\nestimate 0",
         "runtime_error: Save file has sortie 8 with an estimate that is not above 0: 0", ""},
        {"\nplayed 3",              "",
         "runtime_error: Save file has sortie 8 without its played count", ""},
        {"\nplayed 3",              "\nplayed x",              "invalid_argument", ""},
        {"\nresult ongoing",        "",
         "runtime_error: Save file has sortie 8 without its result", ""},
        {"\nresult ongoing",        "\nresult done",
         "runtime_error: Save file has an unknown result: done", ""},
        {"\nestimate 120",          "\nestimate x",            "invalid_argument", ""},
        // Rest (6c-4). Sortie 8 owes its next call at 4000 + 60 * (30 + 30 * 3) = 11200.
        {"\nrested 4500",           "",
         "runtime_error: Save file has no rested", ""},
        {"\nrested 4500",           "\nrested x",              "invalid_argument", ""},
        {"\nrested 4500",           "\nrested -1",
         "runtime_error: Save file has rested before 0: -1", ""},
        {"\nrested 4500",           "\nrested 0",              "", "\nrested 0"},
        {"\nrested 4500",           "\nrested 5000",           "", "\nrested 5000"},
        {"\nrested 4500",           "\nrested 5001",
         "runtime_error: Save file has rested after the clock: 5001, clock 5000", ""},
        {"\nclock 5000\nrested 4500", "\nclock 11300\nrested 11200", "", "\nclock 11300\nrested 11200"},
        {"\nclock 5000\nrested 4500", "\nclock 11300\nrested 11201",
         "runtime_error: Save file has sortie 8 owed a call at 11200, before rested: 11201", ""},
        {"version 5\n",             "version 4\n",
         "runtime_error: Save file is version 4 and has rested", ""},
        // Health in range, in every version (6c-4).
        {"\nhp 37",                 "\nhp 0",
         "runtime_error: Save file has unit 2 with hp 0 of maxHp 160", ""},
        {"\nhp 37",                 "\nhp -5",
         "runtime_error: Save file has unit 2 with hp -5 of maxHp 160", ""},
        {"\nhp 37",                 "\nhp 161",
         "runtime_error: Save file has unit 2 with hp 161 of maxHp 160", ""},
        {"\nhp 37",                 "\nhp 1",                  "", "\nhp 1"},
        {"\nhp 37",                 "\nhp 160",                "", "\nhp 160"},
        {"\nmaxHp 160",             "\nmaxHp 0",
         "runtime_error: Save file has unit 2 with hp 37 of maxHp 0", ""},
        {"\nmaxHp 160",             "\nmaxHp 36",
         "runtime_error: Save file has unit 2 with hp 37 of maxHp 36", ""},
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
        // Cut short: everything there but the marker that says it is whole.
        {"\n[end]",                 "",
         "runtime_error: Save file ends before its end marker", ""},
        // As a build from before the sortie carried its party wrote it: on its floor, and no party.
        {"\n[climber]\nid 5\nname Berta\nrace 1\nlevel 1\nxp 0\nhp 100\nmaxHp 100\nstr 10\ncon 10\nhistory None.", "",
         "runtime_error: Save file has sortie 8 on its floor, but no [climber] or [fallen] block for its party", ""},
    };
    failures += runDamaged(good, cases);

    std::cout << "3. the sortie carrying its party, damaged" << std::endl;
    const std::vector<Broken> carried = {
        {"\nessence 7",             "\nessence x",              "invalid_argument", ""},
        {"\nessence 7",             "",                         "", "\nessence 0"},
        {"\nxp 12",                 "\nxp x",                   "invalid_argument", ""},
        {"\nhp 9",                  "",                         "", "\nhp 100"},
        {"\ninjury Broken Ribs,2,3", "\ninjury Broken Ribs,x,3", "invalid_argument", ""},
        {"\n[fallen]\nid 7",        "\n[fallen]\nid x",         "invalid_argument", ""},
        {"\n[fallen]\nid 7",        "\n[fallen]",
         "runtime_error: Save file has a [fallen] block without an id", ""},
        {"\n[fallen]\nid 7",        "\n[fallen]\nid 99",
         "runtime_error: Save file has a [fallen] block for a unit not on the roster: 99", ""},
        {"\n[fallen]\nid 7",        "\n[fallen]\nid 0",
         "runtime_error: Save file has a [fallen] block for a unit not on the roster: 0", ""},
        {"\n[fallen]\nid 6",        "\n[fallen]\nid 7",
         "runtime_error: Save file has two [fallen] blocks for unit 7 in sortie 8", ""},
        {"\n[fallen]\nid 7",        "\n[fallen]\nid 2",
         "runtime_error: Save file has unit 2 as both a [climber] and a [fallen] in sortie 8", ""},
        // The same, with the [climber] written after the [fallen] it clashes with.
        {"\nturn 8\nskills Alert",  "\nturn 8\nskills Alert\n\n[climber]\nid 6\nname Cass",
         "runtime_error: Save file has unit 6 as both a [climber] and a [fallen] in sortie 8", ""},
        // Berta is on the roster, in Party 2; sortie 8 is The Long Way's.
        {"\n[fallen]\nid 6",        "\n[fallen]\nid 5",
         "runtime_error: Save file has a [fallen] block for unit 5, who is not in the sortie's party in sortie 8", ""},
        {"\n[climber]\nid 2",       "\n[climber]\nid 99",
         "runtime_error: Save file has a [climber] block for a unit not on the roster: 99", ""},
        {"\n[fallen]\nid 7",        "\n[climber]\nid 2\nname Anselm Vey\n\n[fallen]\nid 7",
         "runtime_error: Save file has two [climber] blocks for unit 2 in sortie 8", ""},
        // Berta again, now up there alive in Anselm's place.
        {"\n[climber]\nid 2",       "\n[climber]\nid 5",
         "runtime_error: Save file has a [climber] block for unit 5, who is not in the sortie's party in sortie 8", ""},
        // Cass, of The Long Way, is neither up there nor fallen.
        {"\n[fallen]\nid 6\nname Cass\nfloor 2\ncause crushed, and by something patient\nturn 8\nskills Alert", "",
         "runtime_error: Save file has no [climber] or [fallen] block for unit 6 of the sortie's party in sortie 8", ""},
        // Sortie 9 sent with The Long Way, who are already up there in sortie 8.
        {"\nnumber 9\nparty 1",     "\nnumber 9\nparty 0",
         "runtime_error: Save file has two sorties for party 0: sortie 8 and sortie 9", ""},
        // Sortie 10 sent and not entered, with Eda (Party 3) already copied up there.
        {"\nseed 79",                "\nseed 79\nessence 0\n\n[climber]\nid 8\nname Eda",
         "runtime_error: Save file has [climber] or [fallen] blocks for sortie 10, which is not on its floor yet", ""},
        // The same with Eda fallen instead: the whole party as [fallen] and no [climber]. A check that
        // looked only for climbers would let it load, as if the party had died before entering.
        {"\nseed 79",                "\nseed 79\nessence 0\n\n[fallen]\nid 8\nname Eda",
         "runtime_error: Save file has [climber] or [fallen] blocks for sortie 10, which is not on its floor yet", ""},
        {"\nturn 8\nskills Alert",  "\nturn x\nskills Alert",   "invalid_argument", ""},
        {"\nturn 8\nskills Alert",  "\nturn 8\nskills Alert,",  "", "\nturn 8\nskills Alert"},
        {"\n[camp]",                "\n[climber]\nid 3\n\n[camp]",
         "runtime_error: Save file has a [climber] block before any [sortie]", ""},
        {"\n[camp]",                "\n[fallen]\nid 3\n\n[camp]",
         "runtime_error: Save file has a [fallen] block before any [sortie]", ""},
        // A [climber]'s health is held to its maximum as a [unit]'s is (6c-4).
        {"\nhp 9",                  "\nhp 0",
         "runtime_error: Save file has unit 2 with hp 0 of maxHp 170", ""},
        {"\nhp 9",                  "\nhp 171",
         "runtime_error: Save file has unit 2 with hp 171 of maxHp 170", ""},
        // Sortie 10, not entered, owes its first call at 4200 + 1800 = 6000; sortie 9 at 6300.
        {"\nclock 5000\nrested 4100", "\nclock 6100\nrested 6000", "", "\nclock 6100\nrested 6000"},
        {"\nclock 5000\nrested 4100", "\nclock 6100\nrested 6001",
         "runtime_error: Save file has sortie 10 owed a call at 6000, before rested: 6001", ""},
    };
    failures += runDamaged(carrying, carried);

    // Sortie 8 alone, over and on its way down: back at the end of its last step, 4000 + 60 * (30 + 30
    // * 4) = 13000, plus the march, 1800, plus 1800 times its one wounded over the three who went up.
    std::cout << "3b. a sortie over, and where rest was counted to" << std::endl;
    const std::string overAlone = withoutSorties(carrying, {9, 10});
    const std::vector<Broken> over = {
        {"\nclock 5000\nrested 4100", "\nclock 15500\nrested 15400", "", "\nclock 15500\nrested 15400"},
        {"\nclock 5000\nrested 4100", "\nclock 15500\nrested 15401",
         "runtime_error: Save file has sortie 8 back at 15400, before rested: 15401", ""},
    };
    failures += runDamaged(overAlone, over);

    std::cout << "4. older saves, where rest was counted to" << std::endl;
    failures += older(good, carrying, overAlone);

    if (failures > 0)
    {
        std::cout << "FAIL (" << failures << ")" << std::endl;
        return 1;
    }
    std::cout << "PASS" << std::endl;
    return 0;
}
