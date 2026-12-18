// When a save that fails is told (decided by Girquell, 2026-12-18). NOT part of the game build
// (tasks.json compiles main.cpp and src/*.cpp only). It never touches save.txt: everything it writes goes
// under save_warning_work/, in the folder it runs from. From the repo root, with build/ (ignored by git)
// as the scratch directory:
//
//   mkdir -p build/save_warning
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/save_warning.cpp app/src/*.cpp -o build/save_warning/save_warning
//   (cd build/save_warning && ./save_warning)
//
// Exit 0 and "PASS" is the pass.
//
// The rule: a save that fails warns and the game goes on. Since every round of every menu saves, a
// lasting failure would say it every round, so it is told the first time, then again only once
// SaveWarning::REMIND_EVERY (5 minutes of real time) has gone by since it was last told, for as long as
// saves keep failing. A save that works starts it over, prints nothing, and the next failure is told at
// once.
//
// Saves are made to fail by a folder standing where the .tmp goes, and made to work again by moving it
// away (never deleted: it waits in blocker/ for the next run). The time is passed to saveOrWarn, so
// nothing waits for the clock: 5 minutes is a number added to a time_point.
//
// One run of saves, each checked for the warning printed or not:
//   1. first    -- the first failed save is told.
//   2. quiet    -- failed again 1 minute and 5 minutes less 1 ms after it: not told.
//   3. reminder -- failed again exactly 5 minutes after it was told: told (the threshold counts); 1 s
//                  later, not; 10 minutes after the first, told again.
//   4. reset    -- the folder moved away, a save at 11 minutes works and prints nothing; the folder back,
//                  a save failed 1 s later is told at once, though the last one told was 1 minute ago.
#include "SaveGame.h"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <sstream>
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

static const std::string DIR = "save_warning_work/";
static const std::string PATH = DIR + "save.txt";
static const std::string BLOCKER = DIR + "blocker";
static const std::string WARNING = "Progress could not be saved. Anything saved before is untouched.\n";

static void block()
{
    if (!std::filesystem::exists(BLOCKER))
        std::filesystem::create_directory(BLOCKER);
    std::filesystem::rename(BLOCKER, PATH + ".tmp");
}

static void unblock()
{
    std::filesystem::rename(PATH + ".tmp", BLOCKER);
}

using namespace std::chrono_literals;
using Clock = SaveWarning::Clock;

// One save at `at` after the start; checks that it worked or failed as `works` says, and that it printed
// the warning exactly when `told` says.
static void saveAt(SaveWarning &warning, Clock::duration at, bool works, bool told, const std::string &what)
{
    static const Clock::time_point start = Clock::now();
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;

    std::streambuf *old = std::cout.rdbuf();
    std::ostringstream sink;
    std::cout.rdbuf(sink.rdbuf());
    bool saved = false;
    try
    {
        saved = saveOrWarn(PATH, state, roster, barracks, camp, warning, start + at);
    }
    catch (const std::exception &e)
    {
        std::cout.rdbuf(old);
        check(false, what + ": saveOrWarn threw: " + e.what());
        return;
    }
    std::cout.rdbuf(old);

    check(saved == works, what + (works ? ": the save failed" : ": the save worked"));
    const std::string printed = sink.str();
    check(printed == (told ? WARNING : ""), what + (told ? ": not told" : ": told") + " (printed \"" + printed + "\")");
}

int main()
{
    std::filesystem::create_directories(DIR);
    if (std::filesystem::is_directory(PATH + ".tmp"))
        unblock(); // a run that stopped halfway left it in place

    // The threshold the rule is written against: if it moves, this test has to move with it.
    check(SaveWarning::REMIND_EVERY == 5min, "REMIND_EVERY is not 5 minutes");

    SaveWarning warning;
    block();
    saveAt(warning, 0s, false, true, "first");
    saveAt(warning, 1min, false, false, "quiet at 1 min");
    saveAt(warning, 5min - 1ms, false, false, "quiet at 5 min less 1 ms");
    saveAt(warning, 5min, false, true, "reminder at 5 min");
    saveAt(warning, 5min + 1s, false, false, "quiet at 5 min 1 s");
    saveAt(warning, 10min, false, true, "reminder at 10 min");
    unblock();
    saveAt(warning, 11min, true, false, "reset: the save that works");
    block();
    saveAt(warning, 11min + 1s, false, true, "reset: the next failure");
    unblock();

    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures == 0 ? 0 : 1;
}
