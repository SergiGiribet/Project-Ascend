// A party goes up with what the scout had said as it left (6c-3a, decided 2026-12-18). NOT part of the
// game build (tasks.json compiles main.cpp and src/*.cpp only); it builds its own worlds in memory, and
// what it writes goes under sortie_report_work/, in the folder it runs from -- never app/save.txt. From
// the repo root, with build/ (ignored by git) as the scratch directory:
//
//   mkdir -p build/sortie_report && cp -r app/resources build/sortie_report/
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/sortie_report.cpp app/src/*.cpp -o build/sortie_report/sortie_report
//   (cd build/sortie_report && ./sortie_report)
//
// Exit 0 and "PASS" is the pass.
//
// The bug: entering the floor read the scout's report from GameState::floorReports as it was at that
// moment, not as it was when the party left. The base stays playable while they are away, so a scout
// sent up the same floor after them changed what they found: the line that names a scout who described
// something else came or went with a report the party never heard.
//
// The rule: launchSortie copies the floor's report into the Sortie as they leave, and entering reads it
// from there. The save keeps it, in a [sortiereport] block after its [sortie]; a sortie from a save older
// than that gets its floor's [report] as it loads.
//
// Scenarios (floor 1 is a Hold; a lying scout says Slay, an honest one says Hold):
//   1. copied     -- left with the lie, which is then forgotten at home: they still find the scout
//                    wrong, and the sortie's report is the one they left with.
//   2. later      -- left with the truth, and a lying scout goes up after them: they find nothing wrong.
//   3. none       -- left with no report, and a lying scout goes up after them: nothing wrong either.
//   4. saved      -- left with the lie, saved and loaded, and the lie forgotten at home: entering reads
//                    exactly as it does for the sortie that was never saved; the save has the block.
//   5. old        -- a version 2 save with a sortie waiting and a lie about its floor: the sortie gets
//                    the lie as it loads. A version 2 save with a [sortiereport] block refuses.
//   6. damaged    -- a [sortiereport] before any [sortie], two for one sortie, or one with an unknown
//                    objective type refuse to load.
#include "Incursion.h"
#include "SaveGame.h"
#include "Utils.h"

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

static const std::string DIR = "sortie_report_work/";

static bool has(const std::string &text, const std::string &what)
{
    return text.find(what) != std::string::npos;
}

static Report scoutSaying(const std::string &scout, ObjectiveType type)
{
    Report r;
    r.scout = scout;
    r.scoutId = 2;
    r.sawObjective = true;
    r.sawDanger = true;
    r.claimed = Objective{type, 5, type == ObjectiveType::Hold ? 3 : 0};
    return r;
}

static const Report LIE = scoutSaying("Corvin", ObjectiveType::Slay);
static const Report TRUTH = scoutSaying("Dagny", ObjectiveType::Hold);

static long long realTime = 1000;
static long long realClock() { return realTime; }

// Anselm alone in Party 1, and floor 1 a Hold.
struct World
{
    GameState state;
    Roster roster;
    std::vector<Postings::Moved> moved;
    Postings postings = Postings::fromSave(Barracks(), TrainingCamp(), state, moved);
    std::vector<Encounter> encounters = loadEncounters("resources/encounters.txt");
    std::vector<Injury> injuries = loadInjuries("resources/injuries.txt");
    std::mt19937 rng{3};

    World()
    {
        Unit unit(1);
        unit.setName("Anselm");
        unit.setStats(Stats(500, 500, 500, 500));
        roster.addUnit(unit);
        postings.assignToParty(1, postings.createParty("Party 1"), roster);
        state.nextUnitId = 2;
        state.lastSeen = realTime;
        state.floorObjectives[1] = Objective{ObjectiveType::Hold, 5, 3};
    }

    // Sends Party 1 to floor 1 as main.cpp does; the sortie is the last of state.sorties.
    bool send()
    {
        std::optional<Sortie> sortie;
        std::streambuf *oldOut = std::cout.rdbuf();
        std::streambuf *oldIn = std::cin.rdbuf();
        std::ostringstream sink;
        std::istringstream keys("1\n");
        std::cout.rdbuf(sink.rdbuf());
        std::cin.rdbuf(keys.rdbuf());
        sortie = launchSortie(0, postings.barracks().at(0), roster, state, rng, realClock);
        std::cout.rdbuf(oldOut);
        std::cin.rdbuf(oldIn);
        check(sortie.has_value(), "the party did not set out");
        if (sortie)
            state.sorties.push_back(*sortie);
        return sortie.has_value();
    }

    // The party enters its floor: what the chronicle says as they do.
    std::string enter(Sortie &sortie)
    {
        advanceSortie(sortie, postings.barracks().at(0), roster, state, encounters, injuries);
        return sortie.chronicle;
    }
};

static bool sameReport(const std::optional<Report> &a, const Report &b)
{
    return a && a->scout == b.scout && a->scoutId == b.scoutId && a->sawObjective == b.sawObjective
           && a->sawDanger == b.sawDanger && a->bias == b.bias && a->claimed.type == b.claimed.type
           && a->claimed.difficulty == b.claimed.difficulty && a->claimed.rounds == b.claimed.rounds;
}

static void copied()
{
    World w;
    w.state.floorReports[1] = LIE;
    if (!w.send())
        return;
    Sortie &sortie = w.state.sorties.back();
    check(sameReport(sortie.report, LIE), "copied: the sortie did not leave with the scout's report");
    w.state.floorReports.erase(1);
    check(has(w.enter(sortie), describeMisreport(LIE)),
          "copied: the report forgotten at home after they left, they no longer find the scout wrong");
}

static void later()
{
    World w;
    w.state.floorReports[1] = TRUTH;
    if (!w.send())
        return;
    w.state.floorReports[1] = LIE;
    const std::string chronicle = w.enter(w.state.sorties.back());
    check(!has(chronicle, describeMisreport(LIE)) && !has(chronicle, "had described something else"),
          "later: a scout who went up after them is found wrong by them");
}

static void none()
{
    World w;
    if (!w.send())
        return;
    check(!w.state.sorties.back().report, "none: a sortie with no scout before it left with a report");
    w.state.floorReports[1] = LIE;
    check(!has(w.enter(w.state.sorties.back()), "had described something else"),
          "none: a scout who went up after them is found wrong by them");
}

static std::string readAll(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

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

// The world of `copied`, saved with the party sent and not entered.
static std::string savedWithLie(World &w)
{
    w.state.floorReports[1] = LIE;
    w.send();
    saveGame(DIR + "lie.txt", w.state, w.roster, w.postings.barracks(), w.postings.camp());
    return readAll(DIR + "lie.txt");
}

static void saved()
{
    World w;
    const std::string save = savedWithLie(w);
    if (w.state.sorties.empty())
        return;
    check(has(save, "\n[sortiereport]\nscout Corvin\nscoutId 2\nsawObjective 1\nsawDanger 1\nbias 0\nclaimedType 0\n"),
          "saved: the save has no [sortiereport] block with the lie");

    Loaded l;
    loadText(save, l);
    check(l.outcome == "loaded", "saved: the save does not load: " + l.outcome);
    if (l.outcome != "loaded" || l.state.sorties.size() != 1)
        return;
    check(sameReport(l.state.sorties[0].report, LIE), "saved: the sortie loads without the report it left with");

    World again;
    again.state = l.state;
    again.roster = l.roster;
    std::vector<Postings::Moved> moved;
    again.postings = Postings::fromSave(l.barracks, l.camp, again.state, moved);
    again.state.floorReports.erase(1);
    w.state.floorReports.erase(1);
    const std::string loadedChronicle = again.enter(again.state.sorties.at(0));
    check(loadedChronicle == w.enter(w.state.sorties.at(0)),
          "saved: entering after a save and a load does not read as entering without them");
    check(has(loadedChronicle, describeMisreport(LIE)), "saved: after a load they no longer find the scout wrong");
}

// What a version 2 save of `save` (a version 5 one, with its sortie not entered yet) would have been:
// no clock, no rested, no scale, no estimate, no played or result, no [sortiereport] -- and the lie
// only in the floor's [report].
static std::string asVersion2(std::string save)
{
    save = replaceFirst(save, "version 5\n", "version 2\n");
    save = replaceFirst(save, "\nclock 0\nrested 0\nscale 1\n", "\n");
    const size_t estimate = save.find("\nestimate ");
    if (estimate != std::string::npos)
        save.erase(estimate, save.find('\n', estimate + 1) - estimate);
    save = replaceFirst(save, "\nplayed 0\nresult ongoing\n", "\n");
    const size_t at = save.find("\n[sortiereport]\n");
    const size_t end = save.find("\n\n", at + 1);
    return save.erase(at, end - at);
}

static void old()
{
    World w;
    const std::string save = savedWithLie(w);
    const std::string v2 = asVersion2(save);
    check(has(v2, "\n[report]\nn 1\nscout Corvin\n") && !has(v2, "sortiereport"),
          "old: the version 2 save is not what it should be");
    Loaded l;
    loadText(v2, l);
    check(l.outcome == "loaded" && l.state.sorties.size() == 1 && sameReport(l.state.sorties[0].report, LIE),
          "old: a version 2 sortie does not get its floor's report as it loads: " + l.outcome);

    const std::string withBlock = replaceFirst(v2, "\n[end]\n", "\n[sortiereport]\nscout Corvin\n\n[end]\n");
    check(outcomeOf(withBlock) == "runtime_error: Save file is version 2 and has a [sortiereport] block",
          "old: a version 2 save with a [sortiereport] block gives \"" + outcomeOf(withBlock) + "\"");
}

static void damaged()
{
    World w;
    const std::string save = savedWithLie(w);
    const std::string first = replaceFirst(save, "\n[party]\n", "\n[sortiereport]\nscout Corvin\n\n[party]\n");
    check(outcomeOf(first) == "runtime_error: Save file has a [sortiereport] block before any [sortie]",
          "damaged: a [sortiereport] before any [sortie] gives \"" + outcomeOf(first) + "\"");
    const std::string twice = replaceFirst(save, "\n[end]\n", "\n[sortiereport]\nscout Dagny\n\n[end]\n");
    check(outcomeOf(twice) == "runtime_error: Save file has two [sortiereport] blocks for sortie 1",
          "damaged: two [sortiereport] blocks for one sortie give \"" + outcomeOf(twice) + "\"");
    const std::string block = "\n[sortiereport]\nscout Corvin\nscoutId 2\nsawObjective 1\nsawDanger 1\nbias 0\nclaimedType ";
    const std::string unknown = replaceFirst(save, block + "0\n", block + "9\n");
    check(outcomeOf(unknown) == "runtime_error: Save file has an unknown objective type: 9",
          "damaged: a [sortiereport] with objective type 9 gives \"" + outcomeOf(unknown) + "\"");
}

int main()
{
    std::filesystem::create_directories(DIR);
    try
    {
        std::cout << "1. copied" << std::endl;
        copied();
        std::cout << "2. later" << std::endl;
        later();
        std::cout << "3. none" << std::endl;
        none();
        std::cout << "4. saved" << std::endl;
        saved();
        std::cout << "5. old" << std::endl;
        old();
        std::cout << "6. damaged" << std::endl;
        damaged();
    }
    catch (const std::exception &e)
    {
        check(false, std::string("threw where it should not: ") + e.what());
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL (" + std::to_string(failures) + ")") << std::endl;
    return failures == 0 ? 0 : 1;
}
