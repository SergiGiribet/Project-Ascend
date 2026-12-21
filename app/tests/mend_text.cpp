// What the player is told about rest (6c-4, PR 2: the texts; decided in the team debate of 2026-12-20
// and accepted by Girquell the same day). NOT part of the game build (tasks.json compiles main.cpp and
// src/*.cpp only); it builds its own worlds in memory and never reads or writes app/save.txt. From the
// repo root, with build/ (ignored by git) as the scratch directory:
//
//   mkdir -p build/mend_text && cp -r app/resources build/mend_text/
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/mend_text.cpp app/src/*.cpp -o build/mend_text/mend_text
//   (cd build/mend_text && ./mend_text)
//
// Exit 0 and "PASS" is the pass.
//
// Since PR 1 (rest-6c4) a wound mends with the game clock, 5 HP an hour of game time at home, and never
// in the tower. One verb, "mend", and the lists do not change. What was decided:
//   1. card   -- the unit's sheet (inspectUnits), for a unit wounded and at home -- the bench, a party
//                not sent, the camp -- says when it should be whole, on the line after HP:
//                "  Wounds: should mend in about 14 hours". The time is mendsAt from the clock, in the
//                words and the real minutes of the waiting list (waitPhrase: the scale of this run).
//                Whole, or in the tower, no line.
//   2. launch -- setting out, right before "They reckon on being back ...", one line for the party's
//                wounded, in party order, with the time of the slowest of them: "Beatrice and Hazel
//                are still mending. Left to rest, they would be mended in about 14 hours." Nobody
//                wounded, no line. Only the party being sent counts. It is the player's choice: no
//                question is added and nothing is held back -- "1" still sends them.
//   3. camp   -- a knock at the drills no longer mends at once, so it no longer says it does:
//                "<Name> takes a hard knock at the drills and keeps at it."
//   4. return -- "They come back down still carrying their wounds. Only rest away from the tower will
//                mend them." only when somebody comes back below their maximum; it came out on every
//                return with somebody alive (the debate measured 41 % of them with nobody wounded).
// Every case that has to be reached is counted, and a count at 0 fails the run.
//
// It only uses the public API from before PR 2 (inspectUnits, launchSortie, catchUp, TrainingCamp), so
// it builds against 4286439 and fails there on the text, not on the build.
#include "Incursion.h"
#include "Utils.h"

#include <algorithm>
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

// The line right before the first one that starts with `next`, or "" if there is none.
static std::string lineBefore(const std::string &text, const std::string &next)
{
    const size_t at = text.find("\n" + next);
    if (at == std::string::npos)
        return "";
    const size_t start = text.rfind('\n', at - 1);
    return text.substr(start == std::string::npos ? 0 : start + 1, at - (start == std::string::npos ? 0 : start + 1));
}

static bool has(const std::string &text, const std::string &what) { return text.find(what) != std::string::npos; }

static long long realTime = 0;
static long long realClock() { return realTime; }

static const long long HOUR = 3600;
static const int MAX = 500;

static const std::string COME_BACK =
    "They come back down still carrying their wounds. Only rest away from the tower will mend them.";
static const std::string RECKON = "They reckon on being back";

// Units far too strong for floor 1 to touch, at MAX health unless told otherwise; floor 1 a Hold of 3
// rounds. The game clock and rest are at 0 at real second 1000, at scale 1.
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
        state.floorObjectives[1] = Objective{ObjectiveType::Hold, 5, 3};
        state.lastSeen = 1000;
    }

    void unit(int id, const std::string &name, int hp)
    {
        Unit u(id);
        u.setName(name);
        u.setRace(2);
        u.setStats(Stats(hp, MAX, 500, 500));
        roster.addUnit(u);
        state.nextUnitId = std::max(state.nextUnitId, id + 1);
    }

    int party(const std::string &name, const std::vector<int> &ids)
    {
        const int p = postings.createParty(name);
        for (int id : ids)
            postings.assignToParty(id, p, roster);
        return p;
    }

    // Clock and rest both at game second t, as after a catchUp.
    void at(long long t)
    {
        state.clock = t;
        state.rested = t;
    }

    // The launch dialogue at real second `now`, answering `answer`. A sortie sent is put in the tower.
    std::string send(int p, const std::string &answer = "1", long long now = 1000, bool *sent = nullptr)
    {
        realTime = now;
        std::optional<Sortie> sortie;
        const std::string out = captured(answer + "\n", [&] {
            sortie = launchSortie(p, postings.barracks().at(p), roster, state, rng, realClock);
        });
        if (sortie)
            state.sorties.push_back(*sortie);
        if (sent)
            *sent = sortie.has_value();
        return out;
    }

    std::string catchUpAt(long long now)
    {
        realTime = now;
        return captured("", [&] { catchUp(postings, roster, state, encounters, injuries, rng, realClock); });
    }

    std::string card(int id) const
    {
        return captured(std::to_string(id) + "\n0\n", [&] { inspectUnits(roster, state, postings.barracks()); });
    }
};

static std::string hpLine(int hp) { return "  HP " + std::to_string(hp) + "/500  |  STR 500  |  CON 500\n"; }

// 1. The sheet.
static void card()
{
    // 72 HP short: 72 * 12 = 864 game minutes, 14.4 hours at scale 1.
    {
        World w;
        w.unit(1, "Beatrice", MAX - 72);
        w.party("Bench", {1});
        const std::string c = w.card(1);
        check(has(c, hpLine(MAX - 72) + "  Wounds: should mend in about 14 hours\n"),
              "card: 72 HP short at home, the line after HP is not \"  Wounds: should mend in about 14 hours\":\n" + c);
    }
    // From the clock, not from second 0: ten hours on, it is still 14 hours away.
    {
        World w;
        w.unit(1, "Beatrice", MAX - 72);
        w.at(10 * HOUR);
        const std::string c = w.card(1);
        check(has(c, "  Wounds: should mend in about 14 hours\n"),
              "card: 72 HP short at 10:00, the time is not counted from the clock:\n" + c);
    }
    // On rest's grid: one HP short with 20 game seconds to the next mark is whole in 20 seconds, not 12
    // minutes.
    {
        World w;
        w.unit(1, "Beatrice", MAX - 1);
        w.at(700);
        const std::string c = w.card(1);
        check(has(c, "  Wounds: should mend any time now\n"),
              "card: one HP short 20 seconds before the grid's mark, not \"any time now\" (mendsAt):\n" + c);
    }
    // One HP short on the mark: 12 minutes.
    {
        World w;
        w.unit(1, "Beatrice", MAX - 1);
        const std::string c = w.card(1);
        check(has(c, "  Wounds: should mend within half an hour\n"),
              "card: one HP short, not \"within half an hour\":\n" + c);
    }
    // In the real minutes of this run: 864 game minutes at 10 are 87 real ones.
    {
        World w;
        w.unit(1, "Beatrice", MAX - 72);
        w.state.scale = 10;
        const std::string c = w.card(1);
        check(has(c, "  Wounds: should mend in about an hour\n"),
              "card: 72 HP short at scale 10, not \"in about an hour\":\n" + c);
    }
    {
        World w;
        w.unit(1, "Beatrice", MAX - 72);
        w.state.scale = 1;
        w.state.scaleThisRun = 10;
        const std::string c = w.card(1);
        check(has(c, "  Wounds: should mend in about an hour\n"),
              "card: 72 HP short with this run at scale 10, not \"in about an hour\":\n" + c);
    }
    // Whole: no line.
    {
        World w;
        w.unit(1, "Beatrice", MAX);
        const std::string c = w.card(1);
        check(has(c, hpLine(MAX)) && !has(c, "Wounds") && !has(c, "mend"), "card: whole, and something about wounds:\n" + c);
    }
    // At the camp, a trainee is at home: the line.
    {
        World w;
        w.unit(4, "Dagny", MAX);
        w.unit(5, "Edric", MAX - 24);
        w.postings.addTrainer(4, w.roster);
        w.postings.assignTrainee(4, 5, w.roster);
        const std::string c = w.card(5);
        check(has(c, hpLine(MAX - 24) + "  Wounds: should mend in about 5 hours\n"),
              "card: a trainee 24 HP short, not \"  Wounds: should mend in about 5 hours\":\n" + c);
    }
    // In the tower: the sheet is as they left, and nobody mends up there -- no line, wounded or not.
    {
        World w;
        w.unit(1, "Beatrice", MAX - 72);
        const int p = w.party("Party 1", {1});
        bool sent = false;
        w.send(p, "1", 1000, &sent);
        check(sent, "card: Party 1 was not sent, so the tower is not reached");
        const std::string c = w.card(1);
        check(has(c, "In the tower. This is how they left.") && has(c, hpLine(MAX - 72)),
              "card: Beatrice in the tower, and not the sheet as she left:\n" + c);
        check(!has(c, "Wounds") && !has(c, "mend"), "card: Beatrice in the tower, and a line about mending:\n" + c);
    }
}

// 2. Setting out.
static void launch()
{
    // Nobody wounded: no line, and the dialogue as it was.
    {
        World w;
        w.unit(1, "Beatrice", MAX);
        w.unit(2, "Hazel", MAX);
        w.unit(9, "Ward", MAX - 100); // wounded, at home, and not in the party
        w.party("Bench", {9});
        const int p = w.party("Party 1", {1, 2});
        const std::string out = w.send(p);
        check(has(out, "\n" + RECKON), "launch: no \"They reckon\" line:\n" + out);
        check(!has(out, "mend"), "launch: nobody in the party wounded, and a line about mending:\n" + out);
    }
    // One: singular, and their own time.
    {
        World w;
        w.unit(1, "Beatrice", MAX);
        w.unit(2, "Hazel", MAX - 72);
        const int p = w.party("Party 1", {1, 2});
        const std::string out = w.send(p);
        const std::string expected = "Hazel is still mending. Left to rest, they would be mended in about 14 hours.";
        check(lineBefore(out, RECKON) == expected,
              "launch: one wounded, the line before \"They reckon\" is \"" + lineBefore(out, RECKON) + "\", not \"" + expected + "\"");
    }
    // Two, the first the less hurt: party order, the slowest's time, and from the clock.
    {
        World w;
        w.unit(1, "Beatrice", MAX - 24); // 5 hours
        w.unit(2, "Hazel", MAX - 72);    // 14 hours
        w.unit(9, "Ward", MAX - 400);    // 80 hours, at home, not in the party
        w.party("Bench", {9});
        const int p = w.party("Party 1", {1, 2});
        w.at(10 * HOUR);
        bool sent = false;
        const std::string out = w.send(p, "1", 1000, &sent);
        const std::string expected = "Beatrice and Hazel are still mending. Left to rest, they would be mended in about 14 hours.";
        check(lineBefore(out, RECKON) == expected,
              "launch: two wounded, the line before \"They reckon\" is \"" + lineBefore(out, RECKON) + "\", not \"" + expected + "\"");
        // Never a block nor a question: "1" sends them, as it always did.
        check(sent && has(out, "Party 1 sets out."), "launch: two wounded, and \"1\" did not send them:\n" + out);
        check(out.find('?') == out.rfind('?') && has(out, "Send them in? [1] Yes  [2] Hold back\n"),
              "launch: two wounded, and a question other than \"Send them in?\":\n" + out);
    }
    // Three, and held back: the line is the same, and nothing else changes.
    {
        World w;
        w.unit(1, "Beatrice", MAX - 24);
        w.unit(2, "Hazel", MAX - 72);
        w.unit(3, "Osric", MAX - 1);
        const int p = w.party("Party 1", {1, 2, 3});
        bool sent = true;
        const std::string out = w.send(p, "2", 1000, &sent);
        const std::string expected =
            "Beatrice, Hazel and Osric are still mending. Left to rest, they would be mended in about 14 hours.";
        check(lineBefore(out, RECKON) == expected,
              "launch: three wounded, the line before \"They reckon\" is \"" + lineBefore(out, RECKON) + "\", not \"" + expected + "\"");
        check(!sent && has(out, "They stay in the doorway. Nothing is spent."), "launch: three wounded, held back, and sent:\n" + out);
    }
    // At scale 10 the slowest's 864 game minutes are 87 real ones.
    {
        World w;
        w.unit(1, "Beatrice", MAX - 72);
        w.state.scale = 10;
        const int p = w.party("Party 1", {1});
        const std::string out = w.send(p);
        const std::string expected = "Beatrice is still mending. Left to rest, they would be mended in about an hour.";
        check(lineBefore(out, RECKON) == expected,
              "launch: at scale 10, the line before \"They reckon\" is \"" + lineBefore(out, RECKON) + "\", not \"" + expected + "\"");
    }
}

// 3. The camp's knock.
static void camp()
{
    int knocks = 0;
    const std::vector<Injury> injuries = loadInjuries("resources/injuries.txt");
    for (unsigned int seed = 1; seed <= 3000; ++seed)
    {
        Roster roster;
        for (const auto &u : {std::make_pair(4, "Dagny"), std::make_pair(5, "Edric")})
        {
            Unit unit(u.first);
            unit.setName(u.second);
            unit.setStats(Stats(100, 100, 30, 30));
            roster.addUnit(unit);
        }
        TrainingCamp camp;
        camp.addTrainer(4, roster);
        camp.assignTrainee(4, 5, roster);
        std::mt19937 rng(seed);
        for (const std::string &line : camp.tick(roster, injuries, rng))
        {
            if (!has(line, "knock"))
                continue;
            ++knocks;
            const std::string who = has(line, "Dagny") ? "Dagny" : "Edric";
            check(line == who + " takes a hard knock at the drills and keeps at it.",
                  "camp: seed " + std::to_string(seed) + " tells the knock as \"" + line + "\"");
        }
    }
    check(knocks > 0, "camp: no seed up to 3000 knocks anyone, so the case is not reached");
    std::cout << "  camp: " << knocks << " knocks checked" << std::endl;
}

// The survivors listed after the result line, and whether any of them is below their maximum.
struct Back
{
    int listed = 0;
    bool wounded = false;
};

static Back backIn(const std::string &out)
{
    Back back;
    size_t at = out.find("Tower record: ");
    while (at != std::string::npos && (at = out.find(" - HP ", at)) != std::string::npos)
    {
        at += 6;
        const size_t slash = out.find('/', at);
        const int hp = std::stoi(out.substr(at, slash - at));
        const int max = std::stoi(out.substr(slash + 1));
        ++back.listed;
        if (hp < max)
            back.wounded = true;
    }
    return back;
}

// 4. The return.
static void returning()
{
    int whole = 0;
    int hurt = 0;
    for (int start : {MAX, MAX - 100})
    {
        World w;
        w.unit(1, "Beatrice", start);
        w.unit(2, "Hazel", MAX);
        const int p = w.party("Party 1", {1, 2});
        w.send(p);
        const std::string out = w.catchUpAt(1000 + 10 * HOUR);
        if (!has(out, "=== Sortie 1: Party 1, floor 1 ===") || !w.state.sorties.empty())
        {
            check(false, "return: Party 1 is not back ten hours on:\n" + out);
            continue;
        }
        // Who came back wounded is what the party came back with: the list under the result, which is
        // their health at returnAt (rest at home comes after it is printed).
        const Back back = backIn(out);
        check(back.listed == 2, "return: not two survivors listed after the result:\n" + out);
        if (back.wounded)
        {
            check(has(out, COME_BACK + "\nParty 1 (2/5):\n"),
                  "return: somebody back wounded, and not \"" + COME_BACK + "\" right before the list:\n" + out);
            ++hurt;
        }
        else
        {
            check(!has(out, "carrying their wounds") && !has(out, "will mend them"),
                  "return: nobody back wounded, and the line about wounds:\n" + out);
            check(has(out, "Essence: " + std::to_string(w.state.essence) + "\nParty 1 (2/5):\n"),
                  "return: nobody back wounded, and the list does not follow the result:\n" + out);
            ++whole;
        }
        check(back.wounded == (start < MAX), "return: Beatrice left at " + std::to_string(start)
                                                  + " and the list says otherwise, so the case is not the one meant:\n" + out);
    }
    check(whole > 0, "return: no party came back whole, so the case is not reached");
    check(hurt > 0, "return: no party came back wounded, so the case is not reached");
}

int main()
{
    std::cout << "mend_text" << std::endl;
    try
    {
        card();
        launch();
        camp();
        returning();
    }
    catch (const std::exception &e)
    {
        std::cout << "  FAIL: threw " << e.what() << std::endl;
        ++failures;
    }
    if (failures == 0)
    {
        std::cout << "PASS" << std::endl;
        return 0;
    }
    std::cout << "FAIL (" << failures << ")" << std::endl;
    return 1;
}
