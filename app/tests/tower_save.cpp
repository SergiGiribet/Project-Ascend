// Every menu saves at the end of every round: the tower submenu (decided by Girquell, 2026-12-17), and
// the parties and training camp submenus with it (decided by Girquell, 2026-12-18). NOT part of the
// game build (tasks.json compiles main.cpp and src/*.cpp only). It plays the game's own main() with the
// keyboard replaced, so it runs where it is started and writes save.txt, closed.txt and sessions/ there:
// it refuses to start unless the working directory is under a folder called build and holds no
// main.cpp (every app/ does, worktrees' included). From the repo root, with build/ (ignored by git) as
// the scratch directory:
//
//   mkdir -p build/tower_save && cp -r app/resources build/tower_save/
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/tower_save.cpp app/src/*.cpp -o build/tower_save/tower_save
//   (cd build/tower_save && ./tower_save)
//
// Exit 0 and "PASS" is the pass.
//
// The bug: the game saved only at the end of each round of the main menu, so whatever happened inside
// a submenu reached the disk only once the player left it. Close the window in the tower, after
// sending a party or losing a scout, and the next run had the party at home and the scout alive; in
// the parties or the camp, and what was done there was undone.
//
// Closing the window kills the process: no catch runs and no destructor either. So what counts is what
// is on disk at the moment main() asks for a key it will never get. Each scenario writes a known save
// and plays main() on it with the keys below as the whole keyboard (Keyboard). The first time main()
// asks for one key more, the keyboard copies save.txt to closed.txt, and only then says the input is
// over. closed.txt is what a window closed at that prompt leaves behind, and it must already hold what
// happened. A save made on the way out of main() -- in a catch, in a destructor -- lands in save.txt
// after the copy, and does not count:
//   1. party -- 4 (the tower), 1 (send a party), 1 (Party 1), 1 (send them in): the sortie is in it.
//   2. scout   -- 4, 2 (send a scout), 3 (Corvin, 5 HP), 1 (yes): no scout under 10 HP comes back,
//                 the wound alone kills them, so Corvin is off the roster and in the Necropolis.
//   3. form    -- 2 (the parties), 4 (form a party), Vanguard: the save has a second party, Vanguard.
//   4. slot    -- 3 (the camp), 5 (buy a slot), 1 (yes): 300 essence less 250, and 2 slots.
//   5. trainee -- 3, 2 (assign trainees), 4 (Dagny, the trainer), 5 (Edric): Edric is under Dagny. The
//                 input runs out inside "Who becomes a trainee?", the loop that case runs within the
//                 camp's round, so that loop has to save each trainee too.
// It also checks that the keys did what they were meant to and that the main menu was shown only once:
// the save cannot have come from leaving the submenu.
//
// If main() went on asking after the input is over (readChoice no longer throwing at the end of the
// input), the test would loop for ever: a second request past the end, or a screenful of output after
// it, stops it with exit 1 instead.
//
// It includes main.cpp itself, with main renamed, because what it tests is main.cpp's wiring. That is
// why it builds against the sources from before the change and fails there on the save, not on the build.
#include "Barracks.h"
#include "GameState.h"
#include "Generator.h"
#include "Incursion.h"
#include "Injury.h"
#include "Logger.h"
#include "Necropolis.h"
#include "Postings.h"
#include "Roster.h"
#include "SaveGame.h"
#include "Sortie.h"
#include "Team.h"
#include "TrainingCamp.h"
#include "Unit.h"
#include "Utils.h"

#include <ctime>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

// Everything main.cpp includes is already in, so the rename below reaches only main.cpp's own main().
#define main gameMain
#include "../main.cpp"
#undef main

static int failures = 0;

static void check(bool ok, const std::string &what)
{
    if (!ok)
    {
        std::cout << "  FAIL: " << what << std::endl;
        ++failures;
    }
}

static int count(const std::string &text, const std::string &what)
{
    int n = 0;
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + what.size()))
        ++n;
    return n;
}

static Unit makeUnit(int id, const std::string &name, int hp)
{
    Unit unit(id);
    unit.setName(name);
    unit.setStats(Stats(hp, 100, 10, 10));
    unit.addSkill("Brave");
    return unit;
}

// The save every scenario starts from: Anselm and Brannoc in Party 1, Corvin in no party with 5 HP,
// Dagny a trainer with nobody under her, Edric in nothing, 300 essence, no sortie, nothing climbed.
static void writeStart()
{
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
    roster.addUnit(makeUnit(1, "Anselm", 100));
    roster.addUnit(makeUnit(2, "Brannoc", 100));
    roster.addUnit(makeUnit(3, "Corvin", 5));
    roster.addUnit(makeUnit(4, "Dagny", 100));
    roster.addUnit(makeUnit(5, "Edric", 100));
    state.nextUnitId = 6;
    state.essence = 300;
    const int party = barracks.create("Party 1");
    barracks.assign(1, party, roster);
    barracks.assign(2, party, roster);
    camp.addTrainer(4, roster);
    saveGame("save.txt", state, roster, barracks, camp);
}

// The keyboard: hands main() the keys and, the first time it asks for one more, copies save.txt to
// closed.txt before saying the input is over. A second request past the end means main() did not stop
// there, and would never stop: the test ends with exit 1.
class Keyboard : public std::streambuf
{
public:
    explicit Keyboard(const std::string &keys) : keys_(keys)
    {
        setg(&keys_[0], &keys_[0], &keys_[0] + keys_.size());
    }

    bool closed() const { return closed_; }

protected:
    int_type underflow() override
    {
        if (closed_)
        {
            std::cerr << "FAIL: main() asked for a key again after the input was over." << std::endl;
            std::exit(1);
        }
        closed_ = true;
        std::ifstream from("save.txt", std::ios::binary);
        std::ofstream to("closed.txt", std::ios::binary | std::ios::trunc);
        to << from.rdbuf();
        return traits_type::eof();
    }

private:
    std::string keys_;
    bool closed_ = false;
};

// The screen: keeps what main() prints. Once the keyboard is closed main() has one line left to print,
// the fatal error; a screenful more means it is looping without asking for keys.
class Screen : public std::streambuf
{
public:
    explicit Screen(const Keyboard &keyboard) : keyboard_(keyboard) {}

    const std::string &text() const { return text_; }

protected:
    int_type overflow(int_type c) override
    {
        if (traits_type::eq_int_type(c, traits_type::eof()))
            return traits_type::not_eof(c);
        text_.push_back(traits_type::to_char_type(c));
        if (keyboard_.closed() && ++afterClosed_ > 10000)
        {
            std::cerr << "FAIL: main() keeps printing after the input was over." << std::endl;
            std::exit(1);
        }
        return c;
    }

private:
    const Keyboard &keyboard_;
    std::string text_;
    int afterClosed_ = 0;
};

// Plays main() from the start save with `keys` as the whole of the keyboard, and returns what it printed.
// closed.txt is first overwritten with an empty game, so a copy left by the previous scenario cannot
// pass for this one.
static std::string play(const std::string &keys)
{
    writeStart();
    saveGame("closed.txt", GameState{}, Roster{}, Barracks{}, TrainingCamp{});
    Keyboard input(keys);
    Screen output(input);
    std::streambuf *oldIn = std::cin.rdbuf(&input);
    std::streambuf *oldOut = std::cout.rdbuf(&output);
    std::cin.clear();
    gameMain();
    std::cin.rdbuf(oldIn);
    std::cin.clear();
    std::cout.rdbuf(oldOut);
    return output.text();
}

struct Loaded
{
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
};

// The input ran out once, the main menu was shown once, and `shown` was printed `times` times: the
// keys went where they were meant to, and the submenu was never left.
static void endedIn(const std::string &out, const std::string &scenario, const std::string &shown, int times)
{
    check(count(out, "Fatal error: Input stream is closed.") == 1,
          scenario + ": the input did not run out where it was meant to");
    check(count(out, "  9. Exit") == 1, scenario + ": the main menu came back, so the submenu was left");
    check(count(out, shown) == times,
          scenario + ": \"" + shown + "\" was not shown " + std::to_string(times) + " times");
}

// closed.txt, loaded; a save that does not load is a failure, not a crash.
static bool loadClosed(Loaded &saved, const std::string &scenario)
{
    try
    {
        loadGame("closed.txt", saved.state, saved.roster, saved.barracks, saved.camp);
        return true;
    }
    catch (const std::exception &e)
    {
        check(false, scenario + ": closed.txt does not load: " + e.what());
        return false;
    }
}

static void party()
{
    const std::string out = play("4\n1\n1\n1\n");
    endedIn(out, "party", "=== The Tower ===", 2);
    check(count(out, "Party 1 sets out. Sortie 1.") == 1, "party: Party 1 did not set out");

    Loaded saved;
    if (!loadClosed(saved, "party"))
        return;
    check(saved.state.sorties.size() == 1, "party: the save holds " + std::to_string(saved.state.sorties.size())
                                               + " sorties, not the one sent");
    if (saved.state.sorties.size() == 1)
    {
        check(saved.state.sorties[0].partyIndex == 0, "party: the sortie in the save is not Party 1's");
        check(saved.state.sorties[0].number == 1, "party: the sortie in the save is not number 1");
    }
    check(saved.state.incursionCount == 1, "party: the save's incursionCount is "
                                               + std::to_string(saved.state.incursionCount) + ", not 1");
}

static void scout()
{
    const std::string out = play("4\n2\n3\n1\n");
    endedIn(out, "scout", "=== The Tower ===", 2);
    check(count(out, "Corvin goes up to floor 1 and does not come back.") == 1, "scout: Corvin did not die");

    Loaded saved;
    if (!loadClosed(saved, "scout"))
        return;
    check(!saved.roster.contains(3), "scout: Corvin is still on the roster in the save");
    check(saved.roster.size() == 4, "scout: the save's roster holds " + std::to_string(saved.roster.size())
                                        + " units, not 4");
    const std::vector<DeathRecord> &graves = saved.state.necropolis.records();
    check(graves.size() == 1 && graves[0].name == "Corvin", "scout: Corvin's grave is not in the save");
}

static void form()
{
    const std::string out = play("2\n4\nVanguard\n");
    endedIn(out, "form", "=== The Parties ===", 2);
    check(count(out, "Vanguard forms up, empty and waiting.") == 1, "form: Vanguard did not form");

    Loaded saved;
    if (!loadClosed(saved, "form"))
        return;
    check(saved.barracks.count() == 2, "form: the save holds " + std::to_string(saved.barracks.count())
                                           + " parties, not 2");
    if (saved.barracks.count() == 2)
        check(saved.barracks.at(1).getName() == "Vanguard", "form: the second party in the save is not Vanguard");
}

static void slot()
{
    const std::string out = play("3\n5\n1\n");
    endedIn(out, "slot", "=== Training Camp ===", 2);
    check(count(out, "New trainer slot bought.") == 1, "slot: no slot was bought");

    Loaded saved;
    if (!loadClosed(saved, "slot"))
        return;
    check(saved.state.essence == 50, "slot: the save has " + std::to_string(saved.state.essence)
                                         + " essence, not 50");
    check(saved.camp.purchasedSlots() == 2, "slot: the save has " + std::to_string(saved.camp.purchasedSlots())
                                                + " trainer slots, not 2");
}

static void trainee()
{
    const std::string out = play("3\n2\n4\n5\n");
    endedIn(out, "trainee", "Who becomes a trainee?", 2);
    check(count(out, "=== Training Camp ===") == 1, "trainee: the camp menu came back, so the loop was left");
    check(count(out, "Trainee assigned to the camp.") == 1, "trainee: Edric was not assigned");

    Loaded saved;
    if (!loadClosed(saved, "trainee"))
        return;
    const std::vector<TrainingCamp::Assignment> &camp = saved.camp.assignments();
    check(camp.size() == 1 && camp[0].trainerId == 4 && camp[0].traineeIds == std::vector<int>{5},
          "trainee: the save does not have Edric under Dagny");
}

int main()
{
    // main() reads and writes save.txt where it runs. Under build/ that is a scratch copy; anywhere
    // else it could be somebody's game. And a folder with main.cpp in it is an app/, wherever it is.
    const std::filesystem::path here = std::filesystem::current_path();
    bool underBuild = false;
    for (const std::filesystem::path &part : here)
        underBuild = underBuild || part == "build";
    if (!underBuild || std::filesystem::exists("main.cpp"))
    {
        std::cout << "Refusing to run in " << here.string() << ": it writes save.txt where it runs."
                  << " Run it from a folder under build/ that is not an app/." << std::endl;
        return 2;
    }
    if (!std::filesystem::exists("resources/encounters.txt"))
    {
        std::cout << "No resources/ here: copy app/resources next to the binary first." << std::endl;
        return 2;
    }
    std::filesystem::create_directories("sessions");

    party();
    scout();
    form();
    slot();
    trainee();

    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures == 0 ? 0 : 1;
}
