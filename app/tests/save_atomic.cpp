// A save cut short leaves the save from before intact (decided by Girquell, 2026-12-18). NOT part of the
// game build (tasks.json compiles main.cpp and src/*.cpp only). It never touches save.txt: everything it
// writes goes under save_atomic_work/, in the folder it runs from. From the repo root, with build/
// (ignored by git) as the scratch directory:
//
//   mkdir -p build/save_atomic
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/save_atomic.cpp app/src/*.cpp -o build/save_atomic/save_atomic
//   (cd build/save_atomic && ./save_atomic)
//
// Exit 0 and "PASS" is the pass. POSIX only (Linux, macOS): it cuts the write short with setrlimit.
//
// The bug: saveGame opened the save itself, which empties it, and then wrote it a piece at a time. A
// process that died, or a disk that filled, in between left half a save -- and a save that does not
// hold together refuses to load, so the game could not be opened again. Since every round of every
// menu saves (#17), that window opens many times a session.
//
// The rule: the save is written whole to path + ".tmp", next to it, checked, and only then put in the
// place of the old one. Until that moment the old one is not touched. If anything fails it throws
// std::runtime_error, as it always has, and the old one is still there.
//
// Two scenarios:
//   1. cut short -- a save is on disk; the process may write files of FILE_LIMIT bytes at most
//                   (RLIMIT_FSIZE), and the new save is longer, so writing it fails halfway, the way a
//                   full disk does. saveGame must throw, the half-written .tmp must be gone, and the
//                   save on disk must be the old one, byte for byte, and still load.
//   2. orphan    -- a .tmp left behind by an earlier failure, longer than the new save, is in the way.
//                   The save goes through: it is exactly what a save with nothing in the way writes,
//                   and no .tmp is left behind.
#include "SaveGame.h"

#include <sys/resource.h>

#include <csignal>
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

static const std::string DIR = "save_atomic_work/";
static const std::string PATH = DIR + "save.txt";
static const std::string TMP = PATH + ".tmp";
static const rlim_t FILE_LIMIT = 256;

struct World
{
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;

    // `units` units in one party, `essence` essence: two worlds with different numbers write
    // different saves, and a few units are enough to go well past FILE_LIMIT.
    World(int units, int essence)
    {
        state.essence = essence;
        state.lastSeen = 1; // a version 3 save says when the game last looked (QA, #23): long ago
        const int party = barracks.create("Party 1");
        for (int id = 1; id <= units; ++id)
        {
            Unit unit(id);
            unit.setName("Unit" + std::to_string(id));
            unit.setStats(Stats(100, 100, 10, 10));
            unit.setHistory("Came down the stairs alone, and will not say from how high.");
            unit.addSkill("Brave");
            roster.addUnit(unit);
            barracks.assign(id, party, roster);
        }
        state.nextUnitId = units + 1;
    }

    void save(const std::string &path) const { saveGame(path, state, roster, barracks, camp); }
};

static std::string readAll(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

static void setFileLimit(rlim_t limit)
{
    rlimit r{};
    getrlimit(RLIMIT_FSIZE, &r);
    r.rlim_cur = limit;
    if (setrlimit(RLIMIT_FSIZE, &r) != 0)
        throw std::runtime_error("setrlimit failed");
}

// The limit for as long as it lives, and the one from before after, however the scope is left: a save
// that throws something unexpected must not leave the next scenario writing under the limit.
class FileLimit
{
public:
    explicit FileLimit(rlim_t limit)
    {
        getrlimit(RLIMIT_FSIZE, &original_);
        setFileLimit(limit);
    }
    ~FileLimit() { setFileLimit(original_.rlim_cur); }
    FileLimit(const FileLimit &) = delete;
    FileLimit &operator=(const FileLimit &) = delete;

private:
    rlimit original_{};
};

static void cutShort()
{
    const World before(1, 1);
    const World after(5, 2);
    before.save(PATH);
    const std::string old = readAll(PATH);

    // Nothing may print while the limit is on: if the output is a file, it is a file too.
    bool threw = false;
    std::string what;
    {
        FileLimit limit(FILE_LIMIT);
        try
        {
            after.save(PATH);
        }
        catch (const std::runtime_error &e)
        {
            threw = true;
            what = e.what();
        }
    }

    // The new save has to be longer than the limit, or nothing was cut short.
    after.save(DIR + "uncut.txt");
    check(readAll(DIR + "uncut.txt").size() > FILE_LIMIT, "cut short: the new save is not longer than the limit");

    check(threw, "cut short: saveGame did not throw std::runtime_error");
    check(!std::filesystem::exists(TMP), "cut short: the half-written " + TMP + " was left behind");
    const std::string now = readAll(PATH);
    check(now == old, "cut short: the save on disk is not the one from before (" + std::to_string(now.size())
                          + " bytes, it was " + std::to_string(old.size()) + ")");
    try
    {
        GameState state;
        Roster roster;
        Barracks barracks;
        TrainingCamp camp;
        loadGame(PATH, state, roster, barracks, camp);
        check(state.essence == 1 && roster.size() == 1,
              "cut short: the save on disk loads, but it is not the one from before");
    }
    catch (const std::exception &e)
    {
        check(false, std::string("cut short: the save on disk no longer loads: ") + e.what());
    }
    if (threw)
        std::cout << "  (cut short: \"" << what << "\")" << std::endl;
}

static void orphan()
{
    const World world(3, 7);
    world.save(DIR + "reference.txt");
    {
        std::ofstream junk(TMP, std::ios::binary | std::ios::trunc);
        for (int i = 0; i < 1000; ++i)
            junk << "left behind by a save that never finished\n";
    }

    try
    {
        world.save(PATH);
    }
    catch (const std::exception &e)
    {
        check(false, std::string("orphan: saveGame threw: ") + e.what());
    }
    check(readAll(PATH) == readAll(DIR + "reference.txt"),
          "orphan: the save is not what a save with nothing in the way writes");
    check(!std::filesystem::exists(TMP), "orphan: " + TMP + " is still there after the save");
}

int main()
{
    // Writing past the limit would otherwise kill the process with SIGXFSZ instead of failing.
    std::signal(SIGXFSZ, SIG_IGN);
    std::filesystem::create_directories(DIR);

    // A save that throws where it should not is a failure of the scenario, not a crash of the test.
    for (auto scenario : {cutShort, orphan})
    {
        try
        {
            scenario();
        }
        catch (const std::exception &e)
        {
            check(false, std::string("a save threw where it should not: ") + e.what());
        }
    }

    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures == 0 ? 0 : 1;
}
