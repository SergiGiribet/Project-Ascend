// The game clock (6c-3a, decided 2026-12-18 and 2026-12-19). NOT part of the game build (tasks.json
// compiles main.cpp and src/*.cpp only); it builds its own worlds in memory, and what it writes goes
// under game_clock_work/, in the folder it runs from -- never app/save.txt. From the repo root, with
// build/ (ignored by git) as the scratch directory:
//
//   mkdir -p build/game_clock && cp -r app/resources build/game_clock/
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/game_clock.cpp app/src/*.cpp -o build/game_clock/game_clock
//   (cd build/game_clock && ./game_clock)
//
// Exit 0 and "PASS" is the pass.
//
// The bug: every time in the tower was the computer's, and only catchUp kept it from going back.
// launchSortie and printSorties read it as it was, so with the computer clock wound back a party left
// "before" the last time the game had seen, and came back at once. And the scale was read from
// ASCEND_TIME_SCALE on every run and applied to all of a sortie, so changing it moved the sorties
// already out, time already gone by included.
//
// The rule: the game keeps its own clock, GameState::clock, in game seconds, and every time in the
// tower is read from it. It moves only when real time moves forward (advanceClock), by the real seconds
// times the scale. The scale is the save's; ASCEND_TIME_SCALE, when it is set, runs it for that run; a
// new game starts at 1; a save from before the clock (version 1 or 2) loads at 1. A scale outside 1..1000
// refuses to load or to start.
//
// Scenarios:
//   1. forward   -- the clock moves by the real seconds times the scale, and lastSeen with it. A party
//                   leaves at the clock as it is when they go, moved on to that moment first.
//   2. back      -- a real clock wound back moves nothing, and only what comes after lastSeen counts
//                   once it moves forward again. A party sent then leaves at the game clock, and is
//                   not back until the game clock has gone the whole length of the sortie (the hole:
//                   it used to be back at once).
//   3. rescale   -- a sortie out at scale 1 for half an hour of game time is still half an hour in
//                   when the scale goes to 10; what is left of it goes ten times as fast.
//   4. choose    -- the variable if it is set, else the save's, else 1; a variable that is not a whole
//                   number from 1 to 1000 refuses, as does reading it back from the environment.
//   5. migrate   -- a version 1 and a version 2 save with a sortie out load at scale 1, with the clock
//                   at the last computer time they had seen (a departure after lastSeen included), and
//                   each sortie is back by the 6c-3b calendar from its departure. Saved again, they
//                   are version 4 with that clock and scale 1. One with a clock or a scale line refuses.
//   6. range     -- a version 3 save loads with scale 1 and 1000 and refuses with 0, 1001 and -3; it
//                   refuses without its clock or scale, with a clock before 0, and with a sortie that
//                   left after the clock. It refuses without lastSeen, or with lastSeen 0 or below --
//                   the clock would count every second since 1970 as gone by, and every sortie would
//                   be back at once (QA, #23) -- and with a [sortie] without its departure, which
//                   would have left at second 0. A version 1 or 2 save without lastSeen, or with 0,
//                   still loads: the game wrote them before 6a, and the migration gives the clock the
//                   latest departure instead.
//   7. estimate  -- a sortie stores what the player was told to expect as it leaves (estimateMinutes,
//                   since 6c-3b: 180 for a floor nobody has seen, floor 2 as floor 1), and the waiting
//                   list counts down from that, not from when they will really be back, also once game
//                   time has gone by. A save keeps it and refuses a sortie without one, or with one
//                   that is not above 0; a sortie from a version 1 or 2 save gets sortieMinutes, and one of
//                   those with an estimate line refuses.
//   8. this run  -- ASCEND_TIME_SCALE is never saved over a game that exists (Girquell, 2026-12-19). The
//                   real game, a version 1 save at scale 1, opened with the variable at 50, runs at 50
//                   and saves 1; loaded again without it, it runs at 1. A game saved at 10 and opened
//                   without the variable keeps running at 10. A new game saves the variable,
//                   or NEW_GAME_SCALE without one, which is 1: without the variable the game runs at
//                   normal speed, and the playtest's 10 comes only from ASCEND_TIME_SCALE=10 (Girquell,
//                   2026-12-19). Where a test needs 10 it sets it, never through the default. A bad
//                   variable refuses either way, and changes nothing, not even the clock.
//   9. closed    -- the time the game was closed goes by at the game's own scale, not the variable's
//                   (QA, #24). Last seen at T and opened at T+600 with the variable at 50, the clock
//                   moves 600, not 30,000, and ten seconds later 500 more. A party sent at scale 1 and
//                   opened ten real minutes later with the variable at 50 is still out, 600 game
//                   seconds into its sortie.
#include "Incursion.h"
#include "SaveGame.h"
#include "Utils.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>

static int failures = 0;

static void check(bool ok, const std::string &what)
{
    if (!ok)
    {
        std::cout << "  FAIL: " << what << std::endl;
        ++failures;
    }
}

static const std::string DIR = "game_clock_work/";

// How long Anselm's floor 1 sortie lasts since 6c-3b, in game seconds: a Hold of 3 rounds that does not
// touch him -- the march up, three rounds and the march down (returnAt in Incursion.cpp).
static const long long FLOOR_ONE = 60LL * (MARCH_MINUTES + 3 * STEP_MINUTES + MARCH_MINUTES);

// Runs fn with std::cin reading `input` and std::cout going nowhere; returns what fn threw, if anything.
template <typename F>
static std::string quietly(const std::string &input, F fn)
{
    std::streambuf *oldOut = std::cout.rdbuf();
    std::streambuf *oldIn = std::cin.rdbuf();
    std::ostringstream sink;
    std::istringstream source(input);
    std::cout.rdbuf(sink.rdbuf());
    std::cin.rdbuf(source.rdbuf());
    std::string error;
    try
    {
        fn();
    }
    catch (const std::exception &e)
    {
        error = e.what();
    }
    std::cout.rdbuf(oldOut);
    std::cin.rdbuf(oldIn);
    return error;
}

// A real clock the test sets by hand.
static long long realTime = 0;
static long long realClock() { return realTime; }

// Anselm alone in Party 1, strong enough that floor 1 (an easy Hold) does not matter: what is checked is
// when they are back, not how.
struct World
{
    GameState state;
    Roster roster;
    std::vector<Postings::Moved> moved;
    Postings postings = Postings::fromSave(Barracks(), TrainingCamp(), state, moved);
    std::vector<Encounter> encounters = loadEncounters("resources/encounters.txt");
    std::vector<Injury> injuries = loadInjuries("resources/injuries.txt");
    std::mt19937 rng{1};

    World()
    {
        Unit unit(1);
        unit.setName("Anselm");
        unit.setStats(Stats(500, 500, 500, 500));
        roster.addUnit(unit);
        postings.assignToParty(1, postings.createParty("Party 1"), roster);
        state.nextUnitId = 2;
        state.floorObjectives[1] = Objective{ObjectiveType::Hold, 5, 3};
    }

    // Sends Party 1 with the real clock at `now`, as main.cpp does: to floor 1, or to `floor` when the
    // record lets the dialogue ask.
    bool send(long long now, int floor = 0)
    {
        realTime = now;
        std::optional<Sortie> sortie;
        const std::string keys = (floor > 0 ? std::to_string(floor) + "\n" : std::string()) + "1\n";
        const std::string error = quietly(keys, [&] {
            sortie = launchSortie(0, postings.barracks().at(0), roster, state, rng, realClock);
        });
        check(error.empty(), "launchSortie throws: " + error);
        if (sortie)
            state.sorties.push_back(*sortie);
        return sortie.has_value();
    }

    // catchUp with the real clock at `now`; returns whether Party 1 is out after it.
    bool outAfter(long long now)
    {
        realTime = now;
        const std::string error = quietly("", [&] {
            catchUp(postings, roster, state, encounters, injuries, rng, realClock);
        });
        check(error.empty(), "catchUp throws: " + error);
        return partyIsAway(state, 0);
    }
};

static void forward()
{
    GameState state;
    state.lastSeen = 1000;
    state.clock = 50;
    state.scale = 10;
    advanceClock(state, 1060);
    check(state.clock == 650 && state.lastSeen == 1060,
          "forward: 60 real seconds at scale 10 from 50 give clock " + std::to_string(state.clock)
              + ", lastSeen " + std::to_string(state.lastSeen) + " (650, 1060 expected)");
    advanceClock(state, 1060);
    check(state.clock == 650, "forward: no real time gone by still moved the clock");

    // Sent ten real minutes after the game last looked, at scale 10: they leave at the clock as it is
    // as they go, not as it was last seen.
    World w;
    w.state.lastSeen = 1000;
    w.state.scale = 10;
    if (w.send(1600))
        check(w.state.sorties.at(0).leftAt == 6000 && w.state.clock == 6000 && w.state.lastSeen == 1600,
              "forward: sent 600 real seconds on at scale 10, they left at game second "
                  + std::to_string(w.state.sorties.at(0).leftAt) + ", not 6000");
}

static void back()
{
    GameState state;
    state.lastSeen = 1060;
    state.clock = 650;
    state.scale = 10;
    advanceClock(state, 1000);
    check(state.clock == 650 && state.lastSeen == 1060,
          "back: the real clock wound back 60 seconds moved the game clock to " + std::to_string(state.clock)
              + " or lastSeen to " + std::to_string(state.lastSeen));
    advanceClock(state, 1061);
    check(state.clock == 660 && state.lastSeen == 1061,
          "back: one real second past lastSeen gives clock " + std::to_string(state.clock) + " (660 expected)");

    // Sent with the computer clock a day behind the last time the game saw it.
    World w;
    w.state.lastSeen = 100000;
    w.state.clock = 7200;
    if (!w.send(100000 - 86400))
        return;
    const Sortie &sortie = w.state.sorties.at(0);
    check(sortie.leftAt == 7200, "back: sent with the clock wound back, they left at game second "
                                     + std::to_string(sortie.leftAt) + ", not at the game clock's 7200");
    check(w.state.lastSeen == 100000 && w.state.clock == 7200, "back: sending them moved the clock back");
    check(w.outAfter(100000 - 86400 + 3600), "back: back while the computer clock is still behind (the hole)");
    check(w.outAfter(100000 + FLOOR_ONE - 1), "back: back a second before the whole sortie has gone by");
    check(!w.outAfter(100000 + FLOOR_ONE), "back: not back once the whole sortie has gone by");
}

static void rescale()
{
    World w;
    w.state.lastSeen = 1000;
    if (!w.send(1000))
        return;
    check(w.state.sorties.at(0).leftAt == 0, "rescale: a new clock's first sortie did not leave at 0");
    check(w.outAfter(1000 + 1800), "rescale: back after half an hour of a floor 1 sortie");
    // The next start, with ASCEND_TIME_SCALE=10 (main sets it as it loads).
    w.state.scale = 10;
    check(w.state.clock == 1800 && w.state.sorties.at(0).leftAt == 0,
          "rescale: changing the scale moved the clock or the sortie");
    // Two hours of game time are left: 720 real seconds at scale 10.
    check(w.outAfter(2800 + 719), "rescale: back before the two hours left of it have gone by at the new scale");
    check(!w.outAfter(2800 + 720), "rescale: not back once the two hours left of it have gone by at the new scale");
}

static void choose()
{
    struct Case
    {
        const char *variable;
        std::optional<int> saved;
        int expected; // 0: refused
    };
    const Case cases[] = {
        {nullptr, std::nullopt, 1}, {nullptr, 1, 1}, {nullptr, 7, 7}, {nullptr, 1000, 1000},
        {"3", std::nullopt, 3}, {"3", 7, 3}, {"1", 1000, 1}, {"1000", 1, 1000}, {"010", 1, 10},
        {"0", 7, 0}, {"1001", 7, 0}, {"-1", 7, 0}, {"", 7, 0}, {"abc", 7, 0}, {"10x", 7, 0},
        {" 10", 7, 0}, {"10 ", 7, 0}, {"+10", 7, 0}, {"99999999999", 7, 0}, {"1e2", 7, 0},
    };
    for (const Case &c : cases)
    {
        int got = 0;
        std::string error;
        try
        {
            got = chooseTimeScale(c.variable, c.saved);
        }
        catch (const std::runtime_error &e)
        {
            error = e.what();
        }
        const std::string what = std::string("choose: variable ") + (c.variable ? "\"" + std::string(c.variable) + "\"" : "unset")
                                 + ", saved " + (c.saved ? std::to_string(*c.saved) : "none");
        if (c.expected == 0)
            check(got == 0 && error.find("ASCEND_TIME_SCALE") != std::string::npos,
                  what + " is not refused: gives " + std::to_string(got));
        else
            check(got == c.expected && error.empty(),
                  what + " gives " + std::to_string(got) + " (" + error + "), not " + std::to_string(c.expected));
    }

#ifndef _WIN32
    // As main reads it: the environment, read again on every call.
    setenv("ASCEND_TIME_SCALE", "4", 1);
    check(timeScaleVariable() != nullptr && chooseTimeScale(timeScaleVariable(), 9) == 4,
          "choose: ASCEND_TIME_SCALE=4 does not override a saved 9");
    unsetenv("ASCEND_TIME_SCALE");
    check(timeScaleVariable() == nullptr && chooseTimeScale(timeScaleVariable(), 9) == 9,
          "choose: with ASCEND_TIME_SCALE unset, a saved 9 does not hold");
#endif
}

static std::string readAll(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// What loading `text` gives: "loaded" or the error.
struct Loaded
{
    std::string outcome;
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
};

static void loadText(const std::string &text, Loaded &into)
{
    const std::string path = DIR + "load.txt";
    std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
    try
    {
        into.outcome = loadGame(path, into.state, into.roster, into.barracks, into.camp) ? "loaded" : "no save";
    }
    catch (const std::runtime_error &e)
    {
        into.outcome = std::string("runtime_error: ") + e.what();
    }
    catch (const std::exception &e)
    {
        into.outcome = std::string("exception: ") + e.what();
    }
}

static std::string outcomeOf(const std::string &text)
{
    Loaded l;
    loadText(text, l);
    return l.outcome;
}

static std::string replaceFirst(std::string text, const std::string &from, const std::string &to)
{
    const size_t at = text.find(from);
    if (at == std::string::npos)
        throw std::logic_error("not in the save: " + from);
    return text.replace(at, from.size(), to);
}

// A game from before the clock: Anselm alone in Party 1, up floor 1 since computer second `departed`,
// with the game last seen at computer second 5000. Version 1 has no end marker; version 2 has one.
static std::string oldSave(int version, long long departed)
{
    std::string text = "version " + std::to_string(version) + R"(
essence 25
lastSeen 5000
highestFloor 0
incursionCount 1
nextUnitId 2

[unit]
id 1
name Anselm
race 1
level 1
xp 0
hp 500
maxHp 500
str 500
con 500
history None.

[floor]
n 1
type 1
difficulty 5
rounds 3

[party]
name Party 1
members 1

[camp]
slots 1

[sortie]
number 1
party 0
floor 1
departed )" + std::to_string(departed) + R"(
seed 41
)";
    if (version >= 2)
        text += "\n[end]\n";
    return text;
}

// Loads an old save, checks what it loads as, and plays catchUp on it either side of the moment the
// sortie was due before the clock.
static void migrateOne(int version, long long departed)
{
    const std::string name = "migrate: version " + std::to_string(version) + ", departed " + std::to_string(departed);
    Loaded l;
    loadText(oldSave(version, departed), l);
    check(l.outcome == "loaded", name + ": does not load: " + l.outcome);
    if (l.outcome != "loaded")
        return;
    const long long seen = std::max(5000LL, departed);
    check(l.state.scale == 1, name + ": loads at scale " + std::to_string(l.state.scale) + ", not 1");
    check(l.state.clock == seen && l.state.lastSeen == seen,
          name + ": loads with clock " + std::to_string(l.state.clock) + " and lastSeen "
              + std::to_string(l.state.lastSeen) + ", not both " + std::to_string(seen));
    check(l.state.sorties.size() == 1 && l.state.sorties[0].leftAt == departed,
          name + ": the sortie does not keep its departure");

    // Saved again: version 5, the clock it was given, rest counted to it (6c-4: the sortie's first
    // call is half an hour after it left, after the clock), scale 1.
    saveGame(DIR + "migrated.txt", l.state, l.roster, l.barracks, l.camp);
    const std::string again = readAll(DIR + "migrated.txt");
    check(again.rfind("version 5\n", 0) == 0, name + ": saved again, it is not version 5");
    check(again.find("\nclock " + std::to_string(seen) + "\nrested " + std::to_string(seen) + "\nscale 1\n")
              != std::string::npos,
          name + ": saved again, it does not say clock " + std::to_string(seen) + ", rested at it, and scale 1");

    // Back by the calendar from the same departure: departed + the sortie's length.
    World w;
    w.state = l.state;
    std::vector<Postings::Moved> moved;
    w.roster = l.roster;
    w.postings = Postings::fromSave(l.barracks, l.camp, w.state, moved);
    check(w.outAfter(departed + FLOOR_ONE - 1), name + ": back a second before it was due");
    check(!w.outAfter(departed + FLOOR_ONE), name + ": not back at the second it was due");
}

static void migrate()
{
    migrateOne(1, 4900);
    migrateOne(2, 4900);
    migrateOne(2, 5100); // sent after the last catchUp, and saved at the end of the tower's round

    for (int version : {1, 2})
    {
        const std::string text = oldSave(version, 4900);
        const std::string v = "version " + std::to_string(version);
        check(outcomeOf(replaceFirst(text, "lastSeen 5000\n", "lastSeen 5000\nclock 5000\n"))
                  == "runtime_error: Save file is " + v + " and has a clock",
              "migrate: a " + v + " save with a clock line loads");
        check(outcomeOf(replaceFirst(text, "lastSeen 5000\n", "lastSeen 5000\nscale 1\n"))
                  == "runtime_error: Save file is " + v + " and has a scale",
              "migrate: a " + v + " save with a scale line loads");
    }
}

// A save as the game writes it (version 4 since 6c-3b): clock 9000, scale 10, the sortie out since 8000.
static std::string newSave()
{
    Loaded l;
    loadText(oldSave(2, 4900), l);
    l.state.lastSeen = 6000;
    l.state.clock = 9000;
    l.state.scale = 10;
    l.state.sorties.at(0).leftAt = 8000;
    l.state.sorties.at(0).estimate = 90;
    saveGame(DIR + "new.txt", l.state, l.roster, l.barracks, l.camp);
    return readAll(DIR + "new.txt");
}

static void range()
{
    const std::string save = newSave();
    Loaded l;
    loadText(save, l);
    check(l.outcome == "loaded" && l.state.scale == 10 && l.state.clock == 9000 && l.state.lastSeen == 6000
              && l.state.sorties.size() == 1 && l.state.sorties[0].leftAt == 8000,
          "range: a version 3 save does not load as written: " + l.outcome);

    for (int scale : {1, 1000})
        check(outcomeOf(replaceFirst(save, "\nscale 10\n", "\nscale " + std::to_string(scale) + "\n")) == "loaded",
              "range: scale " + std::to_string(scale) + " does not load");
    for (int scale : {0, 1001, -3})
        check(outcomeOf(replaceFirst(save, "\nscale 10\n", "\nscale " + std::to_string(scale) + "\n"))
                  == "runtime_error: Save file has a scale out of range: " + std::to_string(scale),
              "range: scale " + std::to_string(scale) + " gives \""
                  + outcomeOf(replaceFirst(save, "\nscale 10\n", "\nscale " + std::to_string(scale) + "\n")) + "\"");

    check(outcomeOf(replaceFirst(save, "\nscale 10\n", "\n")) == "runtime_error: Save file has no scale",
          "range: a version 3 save without its scale loads");
    check(outcomeOf(replaceFirst(save, "\nclock 9000\n", "\n")) == "runtime_error: Save file has no clock",
          "range: a version 3 save without its clock loads");
    check(outcomeOf(replaceFirst(save, "\nclock 9000\n", "\nclock -1\n"))
              == "runtime_error: Save file has a clock before 0: -1",
          "range: a clock before 0 loads");
    check(outcomeOf(replaceFirst(save, "\nclock 9000\n", "\nclock 7999\n"))
              == "runtime_error: Save file has sortie 1 leaving at 8000, outside the clock: 7999",
          "range: a sortie that left after the clock loads");
    check(outcomeOf(replaceFirst(save, "\nclock 9000\n", "\nclock 8000\n")) == "loaded",
          "range: a sortie that left at the clock's second does not load");
    check(outcomeOf(replaceFirst(save, "\ndeparted 8000\n", "\ndeparted -1\n"))
              == "runtime_error: Save file has sortie 1 leaving at -1, outside the clock: 9000",
          "range: a sortie that left before 0 loads");

    // What the clock moves from, and when each sortie left (QA, #23).
    check(outcomeOf(replaceFirst(save, "\nlastSeen 6000\n", "\n")) == "runtime_error: Save file has no lastSeen",
          "range: a version 3 save without lastSeen loads");
    for (const std::string seen : {"0", "-1"})
        check(outcomeOf(replaceFirst(save, "\nlastSeen 6000\n", "\nlastSeen " + seen + "\n"))
                  == "runtime_error: Save file has a lastSeen of " + seen + ", before any time the game can have seen",
              "range: a version 3 save with lastSeen " + seen + " gives \""
                  + outcomeOf(replaceFirst(save, "\nlastSeen 6000\n", "\nlastSeen " + seen + "\n")) + "\"");
    check(outcomeOf(replaceFirst(save, "\ndeparted 8000\n", "\n"))
              == "runtime_error: Save file has sortie 1 without its departure",
          "range: a version 3 [sortie] without its departure loads");

    // Before the clock, the game wrote saves without lastSeen (before 6a) and could not have had a sortie
    // out in them; and one with lastSeen 0 and a sortie is still due when it was.
    const std::string noSeen = replaceFirst(oldSave(1, 4900), "lastSeen 5000\n", "");
    check(outcomeOf(noSeen) == "loaded", "range: a version 1 save without lastSeen does not load");
    Loaded zero;
    loadText(replaceFirst(oldSave(2, 4900), "lastSeen 5000\n", "lastSeen 0\n"), zero);
    check(zero.outcome == "loaded" && zero.state.clock == 4900 && zero.state.lastSeen == 4900,
          "range: a version 2 save with lastSeen 0 and a sortie does not load with the clock at its departure: "
              + zero.outcome);
}

static void estimate()
{
    World w;
    w.state.lastSeen = 1000;
    if (!w.send(1000))
        return;
    Sortie &sortie = w.state.sorties.at(0);
    check(sortie.estimate == 180, "estimate: a floor 1 sortie nobody has seen leaves expecting "
                                      + std::to_string(sortie.estimate) + " minutes, not 180");

    // Told to expect ten hours: the list says so, though they are back at 150 minutes.
    sortie.estimate = 600;
    std::ostringstream out;
    std::streambuf *old = std::cout.rdbuf(out.rdbuf());
    printSorties(w.state, w.postings.barracks());
    std::cout.rdbuf(old);
    const std::string list = out.str();
    check(list.find("Expected back in about 10 hours.") != std::string::npos,
          "estimate: the waiting list does not count down from the estimate: " + list);
    // Two game hours on, eight are left (QA, #23: the list was only read as they left).
    w.state.clock += 120 * 60;
    std::ostringstream later;
    old = std::cout.rdbuf(later.rdbuf());
    printSorties(w.state, w.postings.barracks());
    std::cout.rdbuf(old);
    check(later.str().find("Expected back in about 8 hours.") != std::string::npos,
          "estimate: two game hours on, the waiting list does not say eight are left: " + later.str());
    w.state.clock -= 120 * 60;
    check(w.outAfter(1000 + FLOOR_ONE - 1) && !w.outAfter(1000 + FLOOR_ONE),
          "estimate: the estimate moved when they are back");

    // Further up is no further to go since 6c-3b: the march is the same, and floor 2, unseen, is
    // expected like floor 1 (QA, #23: every launch above was to floor 1).
    World up;
    up.state.lastSeen = 1000;
    up.state.highestFloor = 1;
    up.state.floorObjectives[2] = Objective{ObjectiveType::Hold, 5, 3};
    if (up.send(1000, 2))
        check(up.state.sorties.at(0).floor == 2 && up.state.sorties.at(0).estimate == 180,
              "estimate: a floor 2 sortie leaves expecting " + std::to_string(up.state.sorties.at(0).estimate)
                  + " minutes, not 180");

    // Saved and loaded, it is the same.
    Loaded l;
    loadText(newSave(), l);
    check(l.outcome == "loaded" && l.state.sorties.size() == 1 && l.state.sorties[0].estimate == 90,
          "estimate: a version 3 save does not keep it");
    const std::string save = newSave();
    check(outcomeOf(replaceFirst(save, "\nestimate 90\n", "\nestimate 240\n")) == "loaded",
          "estimate: a version 3 save with an estimate of 240 does not load");
    check(outcomeOf(replaceFirst(save, "\nestimate 90\n", "\n"))
              == "runtime_error: Save file has sortie 1 without its estimate",
          "estimate: a version 3 save without it loads");
    check(outcomeOf(replaceFirst(save, "\nestimate 90\n", "\nestimate -5\n"))
              == "runtime_error: Save file has sortie 1 with an estimate that is not above 0: -5",
          "estimate: a save with a negative one loads");
    check(outcomeOf(replaceFirst(save, "\nestimate 90\n", "\nestimate 0\n"))
              == "runtime_error: Save file has sortie 1 with an estimate that is not above 0: 0",
          "estimate: a save with an estimate of 0 loads (6c-3b)");

    // From before the estimate: the formula it left under -- floor 2's, here.
    for (int version : {1, 2})
    {
        const std::string text = replaceFirst(replaceFirst(oldSave(version, 4900), "\nn 1\n", "\nn 2\n"),
                                              "\nfloor 1\n", "\nfloor 2\n");
        Loaded old;
        loadText(text, old);
        check(old.outcome == "loaded" && old.state.sorties.size() == 1 && old.state.sorties[0].estimate == 120,
              "estimate: a version " + std::to_string(version) + " floor 2 sortie does not get 120: " + old.outcome);
        check(outcomeOf(replaceFirst(text, "\nseed 41\n", "\nseed 41\nestimate 120\n"))
                  == "runtime_error: Save file is version " + std::to_string(version) + " and has an estimate for sortie 1",
              "estimate: a version " + std::to_string(version) + " save with an estimate loads");
    }
}

static void thisRun()
{
    Loaded real;
    loadText(oldSave(1, 4900), real);
    check(real.outcome == "loaded", "this run: the version 1 save does not load: " + real.outcome);
    if (real.outcome != "loaded")
        return;
    realTime = real.state.lastSeen;
    applyTimeScale(real.state, "50", true, realClock);
    check(real.state.scale == 1 && real.state.scaleThisRun == 50,
          "this run: opened with the variable at 50, the game's scale is " + std::to_string(real.state.scale)
              + " and this run's " + std::to_string(real.state.scaleThisRun.value_or(0)) + " (1 and 50 expected)");
    const long long clock = real.state.clock;
    advanceClock(real.state, real.state.lastSeen + 10);
    check(real.state.clock == clock + 500, "this run: ten real seconds with the variable at 50 moved the clock by "
                                               + std::to_string(real.state.clock - clock) + ", not 500");
    saveGame(DIR + "this_run.txt", real.state, real.roster, real.barracks, real.camp);
    const std::string saved = readAll(DIR + "this_run.txt");
    check(saved.find("\nscale 1\n") != std::string::npos, "this run: the variable's 50 was saved over the game's 1");

    Loaded again;
    loadText(saved, again);
    check(again.outcome == "loaded", "this run: the save does not load again: " + again.outcome);
    if (again.outcome == "loaded")
    {
        realTime = again.state.lastSeen;
        applyTimeScale(again.state, nullptr, true, realClock);
        const long long before = again.state.clock;
        advanceClock(again.state, again.state.lastSeen + 10);
        check(again.state.scale == 1 && !again.state.scaleThisRun && again.state.clock == before + 10,
              "this run: loaded again without the variable, it does not run at its own 1");
    }

    // A game that exists at 10, without the variable: it keeps its 10, not the new game's 1.
    Loaded ten;
    loadText(newSave(), ten);
    check(ten.outcome == "loaded", "this run: the version 3 save does not load: " + ten.outcome);
    if (ten.outcome == "loaded")
    {
        realTime = ten.state.lastSeen;
        applyTimeScale(ten.state, nullptr, true, realClock);
        const long long before = ten.state.clock;
        advanceClock(ten.state, ten.state.lastSeen + 10);
        check(ten.state.scale == 10 && !ten.state.scaleThisRun && ten.state.clock == before + 100,
              "this run: a game saved at 10, opened without the variable, does not run at its own 10");
    }

    GameState fresh;
    applyTimeScale(fresh, "50", false, realClock);
    check(fresh.scale == 50 && (!fresh.scaleThisRun || *fresh.scaleThisRun == 50),
          "this run: a new game with the variable at 50 does not keep 50 as its scale");
    GameState plain;
    applyTimeScale(plain, nullptr, false, realClock);
    check(GameState::NEW_GAME_SCALE == 1 && plain.scale == 1 && !plain.scaleThisRun,
          "this run: a new game without the variable does not start at 1, normal speed: "
              + std::to_string(plain.scale));
#ifndef _WIN32
    // The playtest, as the player starts it: ASCEND_TIME_SCALE=10 in the environment.
    setenv("ASCEND_TIME_SCALE", "10", 1);
    GameState playtest;
    applyTimeScale(playtest, timeScaleVariable(), false, realClock);
    unsetenv("ASCEND_TIME_SCALE");
    check(playtest.scale == 10, "this run: a new game with ASCEND_TIME_SCALE=10 does not keep 10: "
                                    + std::to_string(playtest.scale));
#endif

    for (bool returning : {true, false})
    {
        GameState bad;
        bad.scale = 7;
        bad.lastSeen = 100;
        realTime = 700;
        std::string error;
        try
        {
            applyTimeScale(bad, "0", returning, realClock);
        }
        catch (const std::runtime_error &e)
        {
            error = e.what();
        }
        check(error.find("ASCEND_TIME_SCALE") != std::string::npos && bad.scale == 7 && !bad.scaleThisRun
                  && bad.clock == 0 && bad.lastSeen == 100,
              std::string("this run: a variable of 0 does not refuse, for ") + (returning ? "a game that exists" : "a new game"));
    }
}

// QA, #24: the time the game was closed went by at the game's own scale, not at the variable's.
static void closed()
{
    // QA's case: last seen at T, opened at T+600 with the variable at 50.
    GameState state;
    state.lastSeen = 1000;
    state.clock = 5000;
    realTime = 1600;
    applyTimeScale(state, "50", true, realClock);
    check(state.clock == 5600 && state.lastSeen == 1600 && state.scale == 1 && state.scaleThisRun == 50,
          "closed: ten real minutes closed at scale 1, opened with the variable at 50, moved the clock by "
              + std::to_string(state.clock - 5000) + ", not 600");
    advanceClock(state, 1610);
    check(state.clock == 6100, "closed: ten real seconds after opening moved the clock by "
                                   + std::to_string(state.clock - 5600) + ", not 500");

    // A party sent at scale 1, out for an hour and a half of game time, and the game closed for ten
    // real minutes: opened with the variable at 50, they are not back. Counting the ten minutes at 50
    // would make them 30,000 game seconds, and the party would come back done, for good.
    World w;
    w.state.lastSeen = 1000;
    check(w.send(1000), "closed: Party 1 is not sent");
    realTime = 1600;
    applyTimeScale(w.state, "50", true, realClock);
    check(w.outAfter(1600), "closed: a party sent at scale 1 and opened ten real minutes later with the "
                            "variable at 50 is already back");
    if (!w.state.sorties.empty())
        check(w.state.clock - w.state.sorties.at(0).leftAt == 600,
              "closed: the party has been out " + std::to_string(w.state.clock - w.state.sorties.at(0).leftAt)
                  + " game seconds, not 600");
}

int main()
{
    std::filesystem::create_directories(DIR);
    try
    {
        std::cout << "1. forward" << std::endl;
        forward();
        std::cout << "2. back" << std::endl;
        back();
        std::cout << "3. rescale" << std::endl;
        rescale();
        std::cout << "4. choose" << std::endl;
        choose();
        std::cout << "5. migrate" << std::endl;
        migrate();
        std::cout << "6. range" << std::endl;
        range();
        std::cout << "7. estimate" << std::endl;
        estimate();
        std::cout << "8. this run" << std::endl;
        thisRun();
        std::cout << "9. closed" << std::endl;
        closed();
    }
    catch (const std::exception &e)
    {
        check(false, std::string("threw where it should not: ") + e.what());
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL (" + std::to_string(failures) + ")") << std::endl;
    return failures == 0 ? 0 : 1;
}
