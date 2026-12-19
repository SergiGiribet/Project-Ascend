// What the player is told while a party is up there (6c-3c, decided 2026-12-18 and 2026-12-19). NOT
// part of the game build (tasks.json compiles main.cpp and src/*.cpp only); it builds its own worlds in
// memory and writes nothing. From the repo root, with build/ (ignored by git) as the scratch directory:
//
//   mkdir -p build/wait_text && cp -r app/resources build/wait_text/
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/wait_text.cpp app/src/*.cpp -o build/wait_text/wait_text
//   (cd build/wait_text && ./wait_text)
//
// Exit 0 and "PASS" is the pass.
//
// The rule: the waiting list counts down from what the player was told as they left (the estimate),
// never from when the party will really be back, and in REAL minutes -- the player waits in real time,
// whatever scale the game runs at. Once the estimate has gone by, strictly, it says they are late, and
// nothing more: that is all the player could know.
//
// Scenarios:
//   1. bands    -- waitLineOf at scale 1, minute by minute and at the second: 10 real minutes or less
//                  "any time now", 30 or less "within half an hour", 60 or less "within the hour",
//                  under 90 "in about an hour", and from 90 "in about N hours", N rounded to the
//                  nearest. A part of a minute counts as a whole one.
//   2. scale    -- the same game minutes are fewer real ones at a higher scale: what is left is
//                  divided by the scale it is given.
//   3. late     -- "They should have been back by now." once the time gone by is past the estimate,
//                  strictly: not at the estimate's own second, at the next one, and a year on.
//   4. oracle   -- the waiting list cannot give the outcome away: the same sortie at every point of
//                  its life (not entered, mid-floor, over and on its way down, wiped) reads the same
//                  at every moment, and so does one with another chronicle, party, essence, seed or
//                  scout's report. Only the estimate, the departure, the clock and the scale move it.
//   5. launch   -- before "Send them in?", the line the party leaves with: "They reckon on being
//                  back in about 3 hours." with the estimate it leaves with (a Retrieve known, 2
//                  hours), in real minutes at this run's scale; said whether they go or not. A floor
//                  nobody has seen reads the same whatever it really is.
//   6. away     -- the first catchUp of a run that brings two sorties or more home says so first:
//                  "While you were away, N sorties came to an end." One alone, or a later call, or
//                  two back in a later call, says nothing; a game loaded again is a new run.
#include "Incursion.h"
#include "Utils.h"

#include <iostream>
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

// Runs fn with std::cin reading `input`; returns what it printed. Throws what fn throws, streams put back.
template <typename F>
static std::string captured(const std::string &input, F fn)
{
    std::streambuf *oldOut = std::cout.rdbuf();
    std::streambuf *oldIn = std::cin.rdbuf();
    std::ostringstream sink;
    std::istringstream source(input);
    std::cout.rdbuf(sink.rdbuf());
    std::cin.rdbuf(source.rdbuf());
    try
    {
        fn();
    }
    catch (...)
    {
        std::cout.rdbuf(oldOut);
        std::cin.rdbuf(oldIn);
        throw;
    }
    std::cout.rdbuf(oldOut);
    std::cin.rdbuf(oldIn);
    return sink.str();
}

static long long realTime = 0;
static long long realClock() { return realTime; }

static const long long MIN = 60;

static const std::string LATE = "They should have been back by now.";

static std::string expected(const std::string &when) { return "Expected back " + when + "."; }

// `parties` parties of one, each unit far too strong for floor 1 to touch, floor 1 a Hold of `rounds`.
// The game clock is at 0 at real second 1000, at scale 1.
struct World
{
    GameState state;
    Roster roster;
    std::vector<Postings::Moved> moved;
    Postings postings = Postings::fromSave(Barracks(), TrainingCamp(), state, moved);
    std::vector<Encounter> encounters = loadEncounters("resources/encounters.txt");
    std::vector<Injury> injuries = loadInjuries("resources/injuries.txt");
    std::mt19937 rng{1};

    explicit World(int parties = 1, int rounds = 3)
    {
        for (int p = 0; p < parties; ++p)
        {
            Unit unit(p + 1);
            unit.setName("U" + std::to_string(p + 1));
            unit.setStats(Stats(500, 500, 500, 500));
            roster.addUnit(unit);
            postings.assignToParty(p + 1, postings.createParty("Party " + std::to_string(p + 1)), roster);
        }
        state.nextUnitId = parties + 1;
        state.floorObjectives[1] = Objective{ObjectiveType::Hold, 5, rounds};
        state.lastSeen = 1000;
    }

    // The launch dialogue at real second `now`, answering `answer` (with the floor first if the record
    // is above 0). Returns what it printed; a sortie sent is put in the tower.
    std::string send(long long now, int party = 0, const std::string &answer = "1", int floor = 1)
    {
        realTime = now;
        std::optional<Sortie> sortie;
        const std::string keys = (state.highestFloor > 0 ? std::to_string(floor) + "\n" : std::string()) + answer + "\n";
        const std::string out = captured(keys, [&] {
            sortie = launchSortie(party, postings.barracks().at(party), roster, state, rng, realClock);
        });
        if (sortie)
            state.sorties.push_back(*sortie);
        return out;
    }

    std::string catchUpAt(long long now)
    {
        realTime = now;
        return captured("", [&] { catchUp(postings, roster, state, encounters, injuries, rng, realClock); });
    }

    std::string list() const
    {
        return captured("", [&] { printSorties(state, postings.barracks()); });
    }
};

static void bands()
{
    // Told to expect ten hours, from game second 0: `left` real minutes before the estimate is up.
    auto at = [](long long left) { return waitLineOf(600, 0, (600 - left) * MIN, 1); };
    const struct { long long left; const char *when; } cases[] = {
        {0, "any time now"}, {1, "any time now"}, {10, "any time now"},
        {11, "within half an hour"}, {30, "within half an hour"},
        {31, "within the hour"}, {60, "within the hour"},
        {61, "in about an hour"}, {89, "in about an hour"},
        {90, "in about 2 hours"}, {149, "in about 2 hours"},
        {150, "in about 3 hours"}, {209, "in about 3 hours"}, {210, "in about 4 hours"},
        {600, "in about 10 hours"},
    };
    for (const auto &c : cases)
        check(at(c.left) == expected(c.when), "bands: " + std::to_string(c.left) + " minutes left reads \""
                                                  + at(c.left) + "\", not \"" + expected(c.when) + "\"");

    // A part of a minute is a whole one: ten minutes and a second is not "any time now".
    check(waitLineOf(600, 0, (590 * MIN) - 1, 1) == expected("within half an hour"),
          "bands: ten minutes and a second left reads " + waitLineOf(600, 0, 590 * MIN - 1, 1));
    check(waitLineOf(600, 0, 590 * MIN, 1) == expected("any time now"),
          "bands: ten minutes left to the second reads " + waitLineOf(600, 0, 590 * MIN, 1));
    // From the departure, wherever it is on the clock.
    check(waitLineOf(180, 50000, 50000, 1) == expected("in about 3 hours"),
          "bands: leaving at 50000 with 180 minutes reads " + waitLineOf(180, 50000, 50000, 1));
    check(waitLineOf(180, 50000, 50000 + 150 * MIN, 1) == expected("within half an hour"),
          "bands: 150 minutes after leaving at 50000 reads " + waitLineOf(180, 50000, 50000 + 150 * MIN, 1));
}

static void scale()
{
    // 180 game minutes are 18 real ones at 10, 30 at 6, 90 at 2, and a few seconds at 1000.
    check(waitLineOf(180, 0, 0, 10) == expected("within half an hour"), "scale: 180 at 10 reads " + waitLineOf(180, 0, 0, 10));
    check(waitLineOf(180, 0, 0, 6) == expected("within half an hour"), "scale: 180 at 6 reads " + waitLineOf(180, 0, 0, 6));
    check(waitLineOf(180, 0, 0, 5) == expected("within the hour"), "scale: 180 at 5 reads " + waitLineOf(180, 0, 0, 5));
    check(waitLineOf(180, 0, 0, 2) == expected("in about 2 hours"), "scale: 180 at 2 reads " + waitLineOf(180, 0, 0, 2));
    check(waitLineOf(180, 0, 0, 1000) == expected("any time now"), "scale: 180 at 1000 reads " + waitLineOf(180, 0, 0, 1000));
    // What is left, not what the estimate was: an hour of game time gone, 120 left, 12 real minutes at 10.
    check(waitLineOf(180, 0, 60 * MIN, 10) == expected("within half an hour"),
          "scale: 120 game minutes left at 10 reads " + waitLineOf(180, 0, 60 * MIN, 10));
    check(waitLineOf(180, 0, 80 * MIN, 10) == expected("any time now"),
          "scale: 100 game minutes left at 10 reads " + waitLineOf(180, 0, 80 * MIN, 10));
    // 100 game minutes and one second at 10 is a part of an eleventh real minute.
    check(waitLineOf(180, 0, 80 * MIN - 1, 10) == expected("within half an hour"),
          "scale: 100 game minutes and a second left at 10 reads " + waitLineOf(180, 0, 80 * MIN - 1, 10));

    // printSorties reads the scale this run goes at: the run's own if it has one, else the game's.
    World w;
    w.send(1000);
    w.state.scale = 10;
    check(w.list().find(expected("within half an hour")) != std::string::npos,
          "scale: the list does not read the game's scale of 10: " + w.list());
    w.state.scaleThisRun = 1;
    check(w.list().find(expected("in about 3 hours")) != std::string::npos,
          "scale: the list does not read this run's scale of 1 over the game's 10: " + w.list());
}

static void late()
{
    check(waitLineOf(180, 0, 180 * MIN, 1) == expected("any time now"),
          "late: at the estimate's own second it reads " + waitLineOf(180, 0, 180 * MIN, 1));
    check(waitLineOf(180, 0, 180 * MIN + 1, 1) == LATE,
          "late: a second past the estimate it reads " + waitLineOf(180, 0, 180 * MIN + 1, 1));
    check(waitLineOf(180, 0, 365LL * 24 * 3600, 1) == LATE,
          "late: a year on it reads " + waitLineOf(180, 0, 365LL * 24 * 3600, 1));
    // Late is game time against the estimate, whatever the scale.
    check(waitLineOf(180, 7000, 7000 + 180 * MIN, 10) == expected("any time now"),
          "late: at the estimate at scale 10 it reads " + waitLineOf(180, 7000, 7000 + 180 * MIN, 10));
    check(waitLineOf(180, 7000, 7000 + 180 * MIN + 1, 10) == LATE,
          "late: a second past the estimate at scale 10 it reads " + waitLineOf(180, 7000, 7000 + 180 * MIN + 1, 10));

    // In the list, the line takes the place of "Expected back ...".
    World w;
    w.send(1000);
    w.state.clock = 180 * MIN + 1;
    check(w.list() == "\n  Sortie 1: Party 1 went up to floor 1. " + LATE + "\n",
          "late: the list reads \"" + w.list() + "\"");
}

static void oracle()
{
    // One sortie, kept at every point of its life: as it left, entered, mid-floor, over and on its way
    // down. Six rounds: in at 0:30, the last round at 3:30, back by 4:30 -- the estimate (unknown floor)
    // is 3:00, so there is a stretch where it is late and still out, and one where it is over and not
    // yet late.
    World w(1, 6);
    w.send(1000);
    std::vector<Sortie> lives{w.state.sorties.at(0)};
    for (long long m : {30, 90, 150, 210})
    {
        w.catchUpAt(1000 + m * MIN);
        if (w.state.sorties.size() == 1)
            lives.push_back(w.state.sorties.at(0));
    }
    check(lives.size() == 5 && lives.back().result == StepResult::Cleared && lives[1].fs && lives[2].played == 3,
          "oracle: the sortie was not caught at every point of its life");

    // And what the player cannot see, changed by hand: a wipe, another party, another seed, more
    // essence, another chronicle, another scout's report.
    Sortie wiped = lives.back();
    wiped.result = StepResult::Lost;
    wiped.climbers.clear();
    wiped.fallen.push_back(Fallen{1, DeathRecord{}});
    wiped.essence = 99;
    wiped.chronicle = "Floor 1: something else entirely.\n";
    wiped.seed = 12345;
    wiped.report = Report{"Somebody", 9, true, Objective{ObjectiveType::Slay, 1, 0}, true, 7};
    lives.push_back(wiped);

    const Sortie &asLeft = lives.front();
    int moments = 0, differ = 0;
    for (int scale : {1, 10})
        for (long long t = 0; t <= 6 * 60 * MIN; t += 7 * MIN + 13)
        {
            GameState state = w.state;
            state.scaleThisRun = scale;
            state.clock = t;
            state.sorties = {asLeft};
            const std::string truth = captured("", [&] { printSorties(state, w.postings.barracks()); });
            ++moments;
            for (const Sortie &other : lives)
            {
                state.sorties = {other};
                if (captured("", [&] { printSorties(state, w.postings.barracks()); }) != truth)
                {
                    if (differ++ == 0)
                        std::cout << "  at game second " << t << ", scale " << scale << ": \"" << truth << "\" vs \""
                                  << captured("", [&] { printSorties(state, w.postings.barracks()); }) << "\"" << std::endl;
                }
            }
            check(truth == "\n  Sortie 1: Party 1 went up to floor 1. "
                               + waitLineOf(asLeft.estimate, asLeft.leftAt, t, scale) + "\n",
                  "oracle: the list does not read waitLineOf: " + truth);
        }
    check(differ == 0, "oracle: the waiting list told " + std::to_string(differ) + " sorties apart by what the "
                           "player cannot know, in " + std::to_string(moments) + " moments");
}

static void launch()
{
    // Floor 1, nobody has seen it: 180 minutes, said as they leave and kept.
    World w;
    const std::string out = w.send(1000);
    check(out.find("They reckon on being back in about 3 hours.\nSend them in? [1] Yes  [2] Hold back\n")
              != std::string::npos,
          "launch: the line before \"Send them in?\" is not \"They reckon on being back in about 3 hours.\": " + out);
    check(w.state.sorties.size() == 1 && w.state.sorties[0].estimate == 180,
          "launch: the sortie does not leave with the 180 minutes it was told");

    // Held back, it was still said: it was asked with it.
    World held;
    const std::string no = held.send(1000, 0, "2");
    check(no.find("They reckon on being back in about 3 hours.\nSend them in?") != std::string::npos
              && held.state.sorties.empty(),
          "launch: held back, the line was not said before the question: " + no);

    // A floor nobody has seen is reckoned like any other, whatever it really is: a Retrieve (120, "about 2
    // hours") or a Hold of 8 rounds (300, "about 5 hours") up there still reads "about 3 hours" (QA, #26).
    for (const Objective &real : {Objective{ObjectiveType::Retrieve, 5, 0}, Objective{ObjectiveType::Hold, 5, 8}})
    {
        World unseen;
        unseen.state.floorObjectives[1] = real;
        const std::string guess = unseen.send(1000);
        check(guess.find("They reckon on being back in about 3 hours.\nSend them in?") != std::string::npos,
              "launch: an unseen floor that is really a " + describeObjective(real)
                  + " is not reckoned like any unseen floor: " + guess);
        check(unseen.state.sorties.size() == 1 && unseen.state.sorties[0].estimate == 180,
              "launch: an unseen floor does not leave with 180 minutes");
    }

    // A Retrieve on a floor already climbed: 120 minutes, two hours.
    World known;
    known.state.highestFloor = 1;
    known.state.floorObjectives[1] = Objective{ObjectiveType::Retrieve, 5, 0};
    const std::string retrieve = known.send(1000, 0, "1", 1);
    check(retrieve.find("They reckon on being back in about 2 hours.\nSend them in?") != std::string::npos,
          "launch: a known Retrieve is not reckoned at about 2 hours: " + retrieve);
    check(known.state.sorties.size() == 1 && known.state.sorties[0].estimate == 120,
          "launch: a known Retrieve does not leave with 120 minutes");

    // At this run's scale of 10, the same 180 game minutes are 18 real ones.
    World fast;
    fast.state.scaleThisRun = 10;
    const std::string quick = fast.send(1000);
    check(quick.find("They reckon on being back within half an hour.\nSend them in?") != std::string::npos,
          "launch: at scale 10 it is not reckoned within half an hour: " + quick);
    check(fast.state.sorties.size() == 1 && fast.state.sorties[0].estimate == 180,
          "launch: at scale 10 the estimate kept is not the 180 game minutes");
}

static const std::string AWAY_TWO = "\nWhile you were away, 2 sorties came to an end.\n\n=== Sortie ";

static void away()
{
    const long long year = 1000 + 365LL * 24 * 3600;

    // Two out, both back in the first call: said first, before the first return.
    World two(2);
    two.send(1000, 0);
    two.send(1000, 1);
    const std::string both = two.catchUpAt(year);
    check(both.compare(0, AWAY_TWO.size(), AWAY_TWO) == 0,
          "away: two back in the first call do not start with the line: " + both.substr(0, 120));
    check(both.find("While you were away") == both.rfind("While you were away"), "away: said twice in one call");

    // Three.
    World three(3);
    for (int p = 0; p < 3; ++p)
        three.send(1000, p);
    const std::string all = three.catchUpAt(year);
    const std::string awayThree = "\nWhile you were away, 3 sorties came to an end.\n\n=== Sortie ";
    check(all.compare(0, awayThree.size(), awayThree) == 0,
          "away: three back do not say 3: " + all.substr(0, 120));

    // One alone says nothing.
    World one;
    one.send(1000);
    const std::string alone = one.catchUpAt(year);
    check(alone.find("While you were away") == std::string::npos && alone.find("=== Sortie 1") != std::string::npos,
          "away: one alone says it, or is not back: " + alone.substr(0, 120));

    // Two back, but not in the run's first call: nothing.
    World later(2);
    later.send(1000, 0);
    later.send(1000, 1);
    later.catchUpAt(1001);
    const std::string second = later.catchUpAt(year);
    check(second.find("While you were away") == std::string::npos && second.find("=== Sortie 2") != std::string::npos,
          "away: two back in a later call say it: " + second.substr(0, 120));

    // The first call brought one; the second brings two: still nothing.
    World staggered(3, 1);
    staggered.state.floorObjectives[2] = Objective{ObjectiveType::Hold, 5, 6};
    staggered.state.highestFloor = 1;
    staggered.send(1000, 0, "1", 1); // one round: back by 2:00
    staggered.send(1000, 1, "1", 2); // six rounds: back after 4:00
    staggered.send(1000, 2, "1", 2);
    const std::string firstCall = staggered.catchUpAt(1000 + 150 * MIN);
    const std::string secondCall = staggered.catchUpAt(year);
    check(firstCall.find("=== Sortie 1") != std::string::npos && firstCall.find("While you were away") == std::string::npos,
          "away: the first call, with one back, is wrong: " + firstCall.substr(0, 120));
    check(secondCall.find("=== Sortie 2") != std::string::npos && secondCall.find("=== Sortie 3") != std::string::npos
              && secondCall.find("While you were away") == std::string::npos,
          "away: two back in the second call say it: " + secondCall.substr(0, 120));

    // A game opened again is a new run: its first call says it again.
    World again(2);
    again.send(1000, 0);
    again.send(1000, 1);
    again.catchUpAt(1001);
    GameState reopened = again.state;
    reopened.caughtUpThisRun = false; // what loadGame gives: it is never saved
    again.state = reopened;
    const std::string back = again.catchUpAt(year);
    check(back.compare(0, AWAY_TWO.size(), AWAY_TWO) == 0,
          "away: the first call of a new run does not say it: " + back.substr(0, 120));
}

int main()
{
    try
    {
        std::cout << "1. bands" << std::endl;
        bands();
        std::cout << "2. scale" << std::endl;
        scale();
        std::cout << "3. late" << std::endl;
        late();
        std::cout << "4. oracle" << std::endl;
        oracle();
        std::cout << "5. launch" << std::endl;
        launch();
        std::cout << "6. away" << std::endl;
        away();
    }
    catch (const std::exception &e)
    {
        check(false, std::string("threw where it should not: ") + e.what());
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL (" + std::to_string(failures) + ")") << std::endl;
    return failures == 0 ? 0 : 1;
}
