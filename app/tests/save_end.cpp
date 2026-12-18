// A save that stops early refuses to load (decided by Girquell, 2026-12-18). NOT part of the game build
// (tasks.json compiles main.cpp and src/*.cpp only). It never touches save.txt: everything it writes
// goes under save_end_work/, in the folder it runs from. From the repo root, with build/ (ignored by
// git) as the scratch directory:
//
//   mkdir -p build/save_end
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/save_end.cpp app/src/*.cpp -o build/save_end/save_end
//   (cd build/save_end && ./save_end)
//
// Exit 0 and "PASS" is the pass.
//
// The bug: loadGame refused a block that did not hold together, but not a file that simply ended. A
// save that stopped between two blocks -- or an empty one -- loaded as a game cut short, without a
// word: whatever came after the cut was gone. Since #18 the game no longer writes such a file itself,
// but a power cut, a sync tool, a hand edit or the disk still can.
//
// The rule: the save is version 2 and its last line is "[end]". A version 2 save without it refuses to
// load, and so does a file with no version line at all -- an empty one included, since every save the
// game ever wrote starts with one. A save from before the marker (version 1) carries none and still
// loads as it always has. A file that does not exist is still a first run.
//
// Scenarios:
//   1. complete  -- a save written now loads, says version 2 first and "[end]" last, and loaded and
//                   saved again comes back byte for byte.
//   2. cut       -- that save cut short at every byte before its "[end]" line is whole refuses to load;
//                   cut between two blocks, it says the end marker is missing.
//   3. empty     -- an empty file, and one of blank lines only, refuse to load. No file at all does not.
//   4. old       -- saves without the marker still load: one shaped like the real app/save.txt of a
//                   version 1 game (copied by hand, the file itself untouched), and one with a sortie
//                   waiting to enter.
//   5. strict    -- the marker means the end: a line after it refuses to load; so does a version 1 save
//                   that carries one, a version the game never wrote, and a first line that is not the
//                   version. A version line is "version 1" or "version 2" and nothing else: "version
//                   2abc" and "version x" are refused with a runtime_error that names them. An "[end]"
//                   line with spaces around it is refused too -- the game never writes one -- and the
//                   error says the marker is malformed, not that it is missing.
//   6. bom       -- a save that starts with a UTF-8 byte order mark, as a Windows editor may write it,
//                   loads like the same save without one, version 1 or version 2: version 1 saves with
//                   one always did (QA, PR #21).
#include "SaveGame.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

static int failures = 0;

static void check(bool ok, const std::string &what)
{
    if (!ok)
    {
        std::cout << "  FAIL: " << what << std::endl;
        ++failures;
    }
}

static const std::string DIR = "save_end_work/";
static const std::string END_LINE = "\n[end]\n";

static std::string readAll(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static void writeAll(const std::string &path, const std::string &text)
{
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << text;
}

// What loading a text gives: "loaded", "no save", or the error, its type and what it says.
struct Loaded
{
    std::string outcome;
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
};

static void loadText(const std::string &text, Loaded &into, bool asFile = true)
{
    const std::string path = DIR + "load.txt";
    std::filesystem::remove(path);
    if (asFile)
        writeAll(path, text);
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

static bool refused(const std::string &outcome)
{
    return outcome != "loaded" && outcome != "no save";
}

// Every kind of block the save has: units, a grave, a floor, a report, two parties, the camp with a
// trainer and a trainee, and a sortie sent and not entered.
static std::string completeSave()
{
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
    state.essence = 17;
    state.lastSeen = 5000;
    state.highestFloor = 3;
    state.incursionCount = 4;
    for (int id = 1; id <= 5; ++id)
    {
        Unit unit(id);
        unit.setName("Unit" + std::to_string(id));
        unit.setStats(Stats(100, 100, 10, 10));
        unit.setHistory("Came down the stairs alone.");
        unit.addSkill("Brave");
        roster.addUnit(unit);
    }
    state.nextUnitId = 6;
    state.necropolis.addRecord(DeathRecord{"Odile", 2, "taken by the dark", 4, {"Alert"}});
    state.floorObjectives[1] = Objective{ObjectiveType::Hold, 38, 3};
    Report report;
    report.scout = "Unit3";
    report.scoutId = 3;
    report.sawObjective = true;
    report.claimed = Objective{ObjectiveType::Hold, 40, 3};
    state.floorReports[1] = report;
    const int first = barracks.create("Party 1");
    barracks.assign(1, first, roster);
    barracks.assign(2, first, roster);
    const int second = barracks.create("Party 2");
    barracks.assign(3, second, roster);
    camp.addTrainer(4, roster);
    camp.assignTrainee(4, 5, roster);
    Sortie sortie;
    sortie.number = 4;
    sortie.partyIndex = first;
    sortie.floor = 1;
    sortie.departedAt = 4900;
    sortie.seed = 77;
    state.sorties.push_back(sortie);

    const std::string path = DIR + "complete.txt";
    saveGame(path, state, roster, barracks, camp);
    return readAll(path);
}

static void complete(const std::string &save)
{
    check(save.rfind("version 2\n", 0) == 0, "complete: the save does not start with \"version 2\"");
    check(save.size() >= END_LINE.size() && save.compare(save.size() - END_LINE.size(), END_LINE.size(), END_LINE) == 0,
          "complete: the save does not end with \"[end]\" on a line of its own");

    Loaded l;
    loadText(save, l);
    check(l.outcome == "loaded", "complete: the save does not load: " + l.outcome);
    if (l.outcome != "loaded")
        return;
    check(l.roster.size() == 5 && l.state.essence == 17 && l.barracks.count() == 2 && l.state.sorties.size() == 1,
          "complete: the save loads, but not as it was written");
    saveGame(DIR + "again.txt", l.state, l.roster, l.barracks, l.camp);
    check(readAll(DIR + "again.txt") == save, "complete: loaded and saved again, it is not the same save");
}

static void cut(const std::string &save)
{
    // Every cut that loses any of the marker line but its newline.
    const size_t whole = save.size() - 1;
    int loaded = 0;
    for (size_t n = 0; n < whole; ++n)
        if (!refused(outcomeOf(save.substr(0, n))))
        {
            if (loaded == 0)
                check(false, "cut: the save cut to " + std::to_string(n) + " of " + std::to_string(save.size())
                                 + " bytes loads (\"" + save.substr(n > 20 ? n - 20 : 0, n > 20 ? 20 : n) + "\" is the end)");
            ++loaded;
        }
    if (loaded > 0)
        std::cout << "  (cut: " << loaded << " of " << whole << " cuts load)" << std::endl;
    check(outcomeOf(save.substr(0, whole)) == "loaded", "cut: the save without its last newline does not load");

    // Between two blocks, the error says what is wrong.
    int boundaries = 0;
    for (size_t at = save.find("\n\n["); at != std::string::npos; at = save.find("\n\n[", at + 1))
    {
        ++boundaries;
        const std::string next = save.substr(at + 2, save.find('\n', at + 2) - at - 2);
        const std::string got = outcomeOf(save.substr(0, at + 1));
        check(got == "runtime_error: Save file ends before its end marker",
              "cut: before " + next + " it gives \"" + got + "\"");
    }
    check(boundaries >= 10, "cut: the save has only " + std::to_string(boundaries) + " block boundaries");
}

static void empty()
{
    check(outcomeOf("") == "runtime_error: Save file is empty", "empty: an empty file gives \"" + outcomeOf("") + "\"");
    check(outcomeOf("\n\n\n") == "runtime_error: Save file is empty",
          "empty: a file of blank lines gives \"" + outcomeOf("\n\n\n") + "\"");
    Loaded none;
    loadText("", none, false);
    check(none.outcome == "no save", "empty: no file at all gives \"" + none.outcome + "\", not a first run");
}

// The real app/save.txt of a game from before the marker, byte for byte as it was on disk on
// 2026-12-18 (last written 2026-11-18).
static const char *const REAL_OLD = R"(version 1
essence 6
lastSeen 1795003404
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

[party]
name Party 1
members 1,2,3,4,5

[camp]
slots 1
)";

// A version 1 save with a party in the tower, not yet on its floor, and its last block a [sortie].
static const char *const OLD_WAITING = R"(version 1
essence 3
lastSeen 2000
highestFloor 2
incursionCount 2
nextUnitId 3

[unit]
id 1
name Anselm
race 1
level 1
xp 0
hp 100
maxHp 100
str 10
con 10
history None.

[unit]
id 2
name Berta
race 1
level 1
xp 0
hp 100
maxHp 100
str 10
con 10
history None.

[party]
name Party 1
members 1,2

[camp]
slots 1

[sortie]
number 3
party 0
floor 2
departed 1900
seed 41
)";

static void old()
{
    Loaded real;
    loadText(REAL_OLD, real);
    check(real.outcome == "loaded", "old: the real save of a version 1 game does not load: " + real.outcome);
    if (real.outcome == "loaded")
    {
        check(real.roster.size() == 5 && real.state.essence == 6 && real.state.highestFloor == 1
                  && real.barracks.count() == 1 && real.barracks.at(0).getMembersIds().size() == 5
                  && real.state.floorObjectives.count(1) == 1,
              "old: the real save of a version 1 game loads, but not as it was written");

        // Saved again, it is a version 2 save, and that loads too.
        saveGame(DIR + "upgraded.txt", real.state, real.roster, real.barracks, real.camp);
        const std::string upgraded = readAll(DIR + "upgraded.txt");
        check(upgraded.rfind("version 2\n", 0) == 0, "old: saved again, it does not say version 2");
        check(outcomeOf(upgraded) == "loaded", "old: saved again, it does not load: " + outcomeOf(upgraded));
    }

    Loaded waiting;
    loadText(OLD_WAITING, waiting);
    check(waiting.outcome == "loaded", "old: a version 1 save with a sortie waiting does not load: " + waiting.outcome);
    if (waiting.outcome == "loaded")
        check(waiting.state.sorties.size() == 1 && waiting.state.sorties[0].number == 3,
              "old: a version 1 save with a sortie waiting loads, but without its sortie");
}

static std::string replaceFirst(std::string text, const std::string &from, const std::string &to)
{
    const size_t at = text.find(from);
    if (at == std::string::npos)
        throw std::logic_error("not in the save: " + from);
    return text.replace(at, from.size(), to);
}

static void strict(const std::string &save)
{
    const std::string after = save + "\n[unit]\nid 9\nname Late\n";
    check(outcomeOf(after) == "runtime_error: Save file goes on after its end marker: [unit]",
          "strict: a block after the marker gives \"" + outcomeOf(after) + "\"");
    check(outcomeOf(save + "\n\n") == "loaded", "strict: blank lines after the marker do not load");

    const std::string oldWithEnd = std::string(OLD_WAITING) + "\n[end]\n";
    check(outcomeOf(oldWithEnd) == "runtime_error: Save file is version 1 and has an end marker",
          "strict: a version 1 save with an end marker gives \"" + outcomeOf(oldWithEnd) + "\"");

    for (const std::string version : {"0", "3", "-1"})
    {
        const std::string text = replaceFirst(save, "version 2\n", "version " + version + "\n");
        check(outcomeOf(text) == "runtime_error: Save file has an unknown version: " + version,
              "strict: version " + version + " gives \"" + outcomeOf(text) + "\"");
    }
    for (const std::string version : {"x", "99999999999", "2abc", "2 ", ""})
    {
        const std::string text = replaceFirst(save, "version 2\n", "version " + version + "\n");
        check(outcomeOf(text) == "runtime_error: Save file has an unknown version: " + version,
              "strict: \"version " + version + "\" gives \"" + outcomeOf(text) + "\"");
    }

    for (const std::string marker : {"[end] ", " [end]", "[end]\t", "[end]\r", "\t[end] "})
    {
        const std::string text = replaceFirst(save, "\n[end]\n", "\n" + marker + "\n");
        check(outcomeOf(text) == "runtime_error: Save file has a malformed end marker: \"" + marker + "\"",
              "strict: the marker \"" + marker + "\" gives \"" + outcomeOf(text) + "\"");
    }

    const std::string noVersion = replaceFirst(save, "version 2\n", "");
    check(outcomeOf(noVersion) == "runtime_error: Save file does not start with its version: essence 17",
          "strict: a save without its version line gives \"" + outcomeOf(noVersion) + "\"");
    const std::string late = replaceFirst(noVersion, "essence 17\n", "essence 17\nversion 2\n");
    check(outcomeOf(late) == "runtime_error: Save file does not start with its version: essence 17",
          "strict: a version line that is not the first gives \"" + outcomeOf(late) + "\"");
}

static const std::string BOM = "\xEF\xBB\xBF";

static void bom(const std::string &save)
{
    Loaded old;
    loadText(BOM + REAL_OLD, old);
    check(old.outcome == "loaded", "bom: a version 1 save with a byte order mark does not load: " + old.outcome);
    if (old.outcome == "loaded")
        check(old.roster.size() == 5 && old.state.essence == 6 && old.barracks.count() == 1
                  && old.state.floorObjectives.count(1) == 1,
              "bom: a version 1 save with a byte order mark loads, but not as it was written");

    Loaded now;
    loadText(BOM + save, now);
    check(now.outcome == "loaded", "bom: a version 2 save with a byte order mark does not load: " + now.outcome);
    if (now.outcome == "loaded")
    {
        saveGame(DIR + "bom_again.txt", now.state, now.roster, now.barracks, now.camp);
        check(readAll(DIR + "bom_again.txt") == save,
              "bom: a version 2 save with a byte order mark, saved again, is not the save without it");
    }

    check(outcomeOf(BOM) == "runtime_error: Save file is empty",
          "bom: a byte order mark alone gives \"" + outcomeOf(BOM) + "\"");
    check(outcomeOf(BOM + save.substr(0, save.size() - END_LINE.size())) == "runtime_error: Save file ends before its end marker",
          "bom: a version 2 save with a byte order mark and no marker does not say the marker is missing");
}

int main()
{
    std::filesystem::create_directories(DIR);

    try
    {
        const std::string save = completeSave();
        std::cout << "1. complete" << std::endl;
        complete(save);
        std::cout << "2. cut" << std::endl;
        cut(save);
        std::cout << "3. empty" << std::endl;
        empty();
        std::cout << "4. old" << std::endl;
        old();
        std::cout << "5. strict" << std::endl;
        strict(save);
        std::cout << "6. bom" << std::endl;
        bom(save);
    }
    catch (const std::exception &e)
    {
        check(false, std::string("threw where it should not: ") + e.what());
    }

    std::cout << (failures == 0 ? "PASS" : "FAIL (" + std::to_string(failures) + ")") << std::endl;
    return failures == 0 ? 0 : 1;
}
