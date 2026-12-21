// Every menu saves at the end of every round: the tower submenu (decided by Girquell, 2026-12-17), and
// the parties and training camp submenus with it (decided by Girquell, 2026-12-18). NOT part of the
// game build (tasks.json compiles main.cpp and src/*.cpp only). It plays the game's own main() with the
// keyboard replaced, so it runs where it is started and writes save.txt, closed.txt and sessions/ there:
// it refuses to start unless the working directory is under a folder called build and holds no
// main.cpp (every app/ does, worktrees' included). From the repo root, with build/ (ignored by git) as
// the scratch directory:
//
//   mkdir -p build/menu_save && cp -r app/resources build/menu_save/
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/menu_save.cpp app/src/*.cpp -o build/menu_save/menu_save
//   (cd build/menu_save && ./menu_save)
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
//                 the wound alone kills them, so Corvin is off the roster and in the Necropolis. The
//                 start save is seen a moment before, so that rest does not mend him first (6c-4).
//   3. form    -- 2 (the parties), 4 (form a party), Vanguard: the save has a second party, Vanguard.
//   4. slot    -- 3 (the camp), 5 (buy a slot), 1 (yes): 300 essence less 250, and 2 slots.
//   5. trainee -- 3, 2 (assign trainees), 4 (Dagny, the trainer), 5 (Edric): Edric is under Dagny. The
//                 input runs out inside "Who becomes a trainee?", the loop that case runs within the
//                 camp's round, so that loop has to save each trainee too.
//   6. unsaved -- a save that cannot be written warns and the game goes on (Girquell, 2026-12-18). A
//                 folder stands where save.txt.tmp goes, so saves fail: through the parties, the
//                 tower and the camp, the trainee loop and the main menu, every place the game saves.
//                 The first failure is told and the rest, seconds later, are not (save_warning has
//                 the timing), and the save on disk is still the start one. Then the folder is moved away
//                 (never deleted: it waits in blocker/ for the next run) and 2, 4, Rearguard saves
//                 everything.
//   7. join    -- 2 (the parties), 1 (assign), 1 (Party 1), 3 (Corvin): Corvin is in Party 1. Nothing is
//                 counted differently -- the same parties, the same roster -- so a save made only when
//                 a count changes, or only after forming a party, would miss it.
//   8. dismiss -- 3 (the camp), 3 (dismiss a trainer), 4 (Dagny): the camp has no trainer, the same
//                 slots and the same essence; a save made only after buying a slot would miss it.
//   9. due     -- the start save with Edric under Dagny and Party 1 sent up floor 1 long ago, so the
//                 sortie is due the moment the game opens. No key at all: the window is closed at the
//                 main menu's first prompt. catchUp has already brought them back, ticked the camp
//                 and rested the bench, and the save on disk must already hold it -- the sortie gone,
//                 Edric's experience, Corvin rested: exactly 5 plus what the game clock gives from 0
//                 to the save's rested, at 1 HP every 12 game minutes (6c-4), and rested at the
//                 clock. The return plays out the same from its seed
//                 whenever it is played, but the camp's tick draws on the session's rng: closing
//                 before the save would let the player roll the camp again (decided by Girquell,
//                 2026-12-18: save right after catchUp).
//  10. odds    -- 4 (the tower), 2 (send a scout), 3 (Corvin), and the window closed at "Send them up
//                 to floor 1?". By then the scout's read of the odds is on screen, and it depends on
//                 floor 1's objective, rolled from the session's rng: the save on disk must already
//                 have that objective, or closing here and scouting again would roll the floor anew
//                 (decided by Girquell, 2026-12-18). Its presence is checked, not its value.
//  11. nobody  -- 4, 2, 99 (nobody has that id): refused, and nothing rolled -- the save has no
//                 objective for floor 1.
//  12. kept    -- as 10 on a save where floor 1 was rolled already, and 2 (no) to the question. The
//                 save made before it (copied to asked.txt while main() waits for the answer) and the
//                 one when the window is closed back in the tower must both still have floor 1 as it
//                 was: neither main() nor the mission may roll it again. A roll again could come out
//                 the same by chance, Retrieve at 7, about 1 in 230: a miss, never a false failure.
//  13. tower   -- as 9, but Party 1 is due two seconds after the game opens, so the main menu still
//                 lists it as out. 4 (the tower), and while the tower asks for a key the clock passes
//                 the moment they are due; then 6 (not an option), 1 (send a party), 1 (Party 1). The
//                 tower submenu calls catchUp at the start of each of its rounds too (decided by
//                 Girquell, 2026-12-18): the next round tells the whole return there -- the heading,
//                 the camp after it -- and Party 1 is home, not "already in the tower". The window is
//                 closed inside the sending, and the save on disk must already hold the return: the
//                 save comes right after that catchUp, as at the main menu. The test waits for the
//                 real clock, about two seconds; the length of a floor 1 sortie is written here
//                 (towerDueAt), and if it changes the scenario says the party was back too soon or
//                 never, rather than passing. Corvin is rested exactly as in 9: at this clock, a few
//                 hours, 5 plus 17 -- no longer whole as he was before rest went with the clock.
//  14. mend    -- the start save at scale 1000 with Anselm, in Party 1, at 40/100. 4 (the tower), and
//                 while the tower asks for a key three real seconds go by, three thousand game seconds;
//                 then 1 (send a party), 1 (Party 1), and the window closed at "Send them in?". A party
//                 leaves with the health the dialogue prints, the health at the last catchUp (6c-4),
//                 so sending one starts with a catchUp and a save (QA, debate 6c-4): the save on disk
//                 must already have rest counted to past those three seconds, and Anselm at 40 plus
//                 what they give, as the dialogue printed him. Without it the party would leave with
//                 the health of whenever the tower's prompt was opened.
//  15. looked  -- the same, with 2 (send a scout), 3 (Corvin), and the window closed at "Send them up
//                 to floor 1?": sending a scout starts with a catchUp and a save too, so the wound lands
//                 on the health of now and not of when the prompt was opened.
// Every scenario also checks that the keys did what they were meant to, and all but 6 that the main menu
// was shown only once: the save cannot have come from leaving the submenu.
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

#include <chrono>
#include <ctime>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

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
    state.lastSeen = 1; // a version 3 save says when the game last looked (QA, #23): long ago
    const int party = barracks.create("Party 1");
    barracks.assign(1, party, roster);
    barracks.assign(2, party, roster);
    camp.addTrainer(4, roster);
    saveGame("save.txt", state, roster, barracks, camp);
}

// Ends the test at once, from inside a streambuf. An exception must never leave one: the stream would
// swallow it into badbit, readChoice would read 0, and main() could loop for ever on "Invalid choice"
// without asking either streambuf for anything that stops it.
[[noreturn]] static void stopFromStream(const std::string &what)
{
    std::cerr << "FAIL: " << what << std::endl;
    std::exit(1);
}

// The keyboard: hands main() the keys and, the first time it asks for one more, copies save.txt to
// closed.txt before saying the input is over. A second request past the end means main() did not stop
// there, and would never stop: the test ends with exit 1.
//
// The keys may come in several parts: when one runs out and another follows, `between` is called and
// the next part is handed out, so a scenario can change the world under main() while it waits for a key.
class Keyboard : public std::streambuf
{
public:
    explicit Keyboard(const std::vector<std::string> &parts, std::function<void()> between = {})
        : parts_(parts), between_(std::move(between))
    {
        setg(&parts_[0][0], &parts_[0][0], &parts_[0][0] + parts_[0].size());
    }

    bool closed() const { return closed_; }

protected:
    int_type underflow() override
    {
        try
        {
            return nextKey();
        }
        catch (const std::exception &e)
        {
            stopFromStream(std::string("the keyboard threw: ") + e.what());
        }
        catch (...)
        {
            stopFromStream("the keyboard threw");
        }
    }

private:
    int_type nextKey()
    {
        if (next_ < parts_.size())
        {
            if (between_)
            {
                try
                {
                    between_();
                }
                catch (const std::exception &e)
                {
                    stopFromStream(std::string("changing the world between the keys threw: ") + e.what());
                }
            }
            std::string &part = parts_[next_++];
            setg(&part[0], &part[0], &part[0] + part.size());
            return traits_type::to_int_type(part[0]);
        }
        if (closed_)
            stopFromStream("main() asked for a key again after the input was over.");
        closed_ = true;
        std::ifstream from("save.txt", std::ios::binary);
        std::ofstream to("closed.txt", std::ios::binary | std::ios::trunc);
        to << from.rdbuf();
        return traits_type::eof();
    }

    std::vector<std::string> parts_;
    std::function<void()> between_;
    size_t next_ = 1;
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
        try
        {
            return keep(c);
        }
        catch (const std::exception &e)
        {
            stopFromStream(std::string("the screen threw: ") + e.what());
        }
        catch (...)
        {
            stopFromStream("the screen threw");
        }
    }

private:
    int_type keep(int_type c)
    {
        if (traits_type::eq_int_type(c, traits_type::eof()))
            return traits_type::not_eof(c);
        text_.push_back(traits_type::to_char_type(c));
        if (keyboard_.closed() && ++afterClosed_ > 10000)
            stopFromStream("main() keeps printing after the input was over.");
        return c;
    }

    const Keyboard &keyboard_;
    std::string text_;
    int afterClosed_ = 0;
};

// Plays main() from the start save with `parts` as the whole of the keyboard (see Keyboard for
// `between`), and returns what it printed. closed.txt is first overwritten with an empty game, so a copy
// left by the previous scenario cannot pass for this one. `ready`, if given, runs once the start save
// is written, right before main().
static std::string play(const std::vector<std::string> &parts, std::function<void()> between = {},
                        const std::function<void()> &ready = {})
{
    writeStart();
    saveGame("closed.txt", GameState{}, Roster{}, Barracks{}, TrainingCamp{});
    if (ready)
        ready();
    Keyboard input(parts, std::move(between));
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
    const std::string out = play({"4\n1\n1\n1\n"});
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

// The start save, last seen now rather than long ago: at scale 1 the few seconds before the scout is
// sent mend nothing, and Corvin goes up at 5 HP. Seen long ago, rest would have made him whole (6c-4).
static void writeSeenNow()
{
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
    loadGame("save.txt", state, roster, barracks, camp);
    state.lastSeen = nowSeconds();
    saveGame("save.txt", state, roster, barracks, camp);
}

static void scout()
{
    const std::string out = play({"4\n2\n3\n1\n"}, {}, writeSeenNow);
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
    const std::string out = play({"2\n4\nVanguard\n"});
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
    const std::string out = play({"3\n5\n1\n"});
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
    const std::string out = play({"3\n2\n4\n5\n"});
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

// What the game says when a save fails (Girquell, 2026-12-18: it warns and goes on).
static const std::string SAVE_FAILED = "Progress could not be saved. Anything saved before is untouched.";

// Where the obstacle waits between runs: a folder moved into the place of save.txt.tmp makes the
// .tmp impossible to open, so every save fails until it is moved out again. Moved, never deleted.
static const std::string BLOCKER = "blocker";

static void block()
{
    if (!std::filesystem::exists(BLOCKER))
        std::filesystem::create_directory(BLOCKER);
    std::filesystem::rename(BLOCKER, "save.txt.tmp");
}

static void unblock()
{
    std::filesystem::rename("save.txt.tmp", BLOCKER);
}

// 6. unsaved -- while saves cannot be written, through every place the game saves:
//                 2 (the parties), 4, Vanguard, 7 (not an option), 6 (back);
//                 4 (the tower), 3 (back);
//                 3 (the camp), 2, 4 (Dagny), 5 (Edric), 0 (the trainee loop), 7 (back).
//               Every save fails -- the parties, the tower and the camp submenus, the trainee loop
//               and the main menu -- the first is told, and the game goes on. The save on disk is
//               still the start one (copied to blocked.txt the moment main() asks for more). Then
//               the obstacle goes: 2, 4, Rearguard, and that round saves everything, Vanguard and
//               Edric too.
static void unsaved()
{
    // The obstacle goes in once the start save is down, and comes out when the first part of the keys
    // runs out, right after the save on disk is copied to blocked.txt.
    const std::string out = play({"2\n4\nVanguard\n7\n6\n4\n3\n3\n2\n4\n5\n0\n7\n", "2\n4\nRearguard\n"}, [] {
        std::ifstream from("save.txt", std::ios::binary);
        std::ofstream to("blocked.txt", std::ios::binary | std::ios::trunc);
        to << from.rdbuf();
        to.close();
        unblock();
    }, [] {
        saveGame("blocked.txt", GameState{}, Roster{}, Barracks{}, TrainingCamp{}); // none left from before
        block();
    });
    if (std::filesystem::exists("save.txt.tmp") && std::filesystem::is_directory("save.txt.tmp"))
        unblock(); // the game stopped before the keyboard moved it out

    check(count(out, "Fatal error: Could not") == 0, "unsaved: a save that failed stopped the game");
    check(count(out, SAVE_FAILED) == 1, "unsaved: \"" + SAVE_FAILED + "\" was said "
                                            + std::to_string(count(out, SAVE_FAILED)) + " times, not once");
    check(count(out, "Rearguard forms up, empty and waiting.") == 1,
          "unsaved: the game did not go on after the saves failed");
    // The main menu is shown 4 times here (the ways back are part of the keys), so not endedIn.
    check(count(out, "Fatal error: Input stream is closed.") == 1,
          "unsaved: the input did not run out where it was meant to");
    check(count(out, "  9. Exit") == 4, "unsaved: the main menu was not shown 4 times");
    check(count(out, "=== The Tower ===") == 1, "unsaved: the tower submenu was not shown once");
    check(count(out, "Trainee assigned to the camp.") == 1, "unsaved: Edric was not assigned");
    check(count(out, "=== The Parties ===") == 5, "unsaved: the parties submenu was not shown 5 times");

    GameState blockedState;
    Roster blockedRoster;
    Barracks blockedBarracks;
    TrainingCamp blockedCamp;
    try
    {
        loadGame("blocked.txt", blockedState, blockedRoster, blockedBarracks, blockedCamp);
        check(blockedBarracks.count() == 1 && blockedRoster.size() == 5,
              "unsaved: while saves failed, the save on disk was not the start one");
    }
    catch (const std::exception &e)
    {
        check(false, std::string("unsaved: while saves failed, the save on disk stopped loading: ") + e.what());
    }

    Loaded saved;
    if (!loadClosed(saved, "unsaved"))
        return;
    check(saved.barracks.count() == 3, "unsaved: once saves work again, the save holds "
                                           + std::to_string(saved.barracks.count()) + " parties, not 3");
    const std::vector<TrainingCamp::Assignment> &camp = saved.camp.assignments();
    check(camp.size() == 1 && camp[0].traineeIds == std::vector<int>{5},
          "unsaved: once saves work again, the save does not have Edric under Dagny");
}

// QA's surviving mutants on #17: a submenu that saves only after one kind of action, or only when a count
// changes. These two actions change no count at all.
static void join()
{
    const std::string out = play({"2\n1\n1\n3\n"});
    endedIn(out, "join", "=== The Parties ===", 2);
    check(count(out, "Corvin joins Party 1.") == 1, "join: Corvin did not join Party 1");

    Loaded saved;
    if (!loadClosed(saved, "join"))
        return;
    check(saved.barracks.count() == 1 && saved.barracks.teamOfUnit(3) == 0,
          "join: the save does not have Corvin in Party 1");
}

static void dismiss()
{
    const std::string out = play({"3\n3\n4\n"});
    endedIn(out, "dismiss", "=== Training Camp ===", 2);
    check(count(out, "Which trainer do you want to dismiss?") == 1, "dismiss: the camp did not ask who to dismiss");

    Loaded saved;
    if (!loadClosed(saved, "dismiss"))
        return;
    check(saved.camp.assignments().empty(), "dismiss: the save still has Dagny as a trainer");
    check(saved.camp.purchasedSlots() == 1 && saved.state.essence == 300,
          "dismiss: the save's slots or essence changed");
}

// Corvin, 5/100 and at home since game second 0 in the start save, as the save has him: 5 plus what
// rest gives from 0 to where the save counted it, 1 HP every 12 game minutes, and rest counted to the
// clock -- the save comes right after a catchUp.
static void checkCorvinRested(const Loaded &saved, const std::string &scenario)
{
    const long long expected = std::min(100LL, 5 + saved.state.rested / (60LL * REST_MINUTES_PER_HP));
    check(saved.state.rested == saved.state.clock,
          scenario + ": the save does not have rest counted to its clock: rested " + std::to_string(saved.state.rested)
              + ", clock " + std::to_string(saved.state.clock));
    check(saved.roster.contains(3) && saved.roster.findUnitById(3).getStats().getHealth() == expected,
          scenario + ": the save does not have Corvin rested to " + std::to_string(expected) + ": "
              + (saved.roster.contains(3) ? std::to_string(saved.roster.findUnitById(3).getStats().getHealth())
                                          : std::string("not on the roster")));
}

// The start save, and on top of it: Edric a trainee under Dagny, and Party 1 (Anselm and Brannoc) sent
// up floor 1 at second 0 of the game clock, so it is long due; nothing seen since second 1.
static void writeDue()
{
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
    loadGame("save.txt", state, roster, barracks, camp);
    camp.assignTrainee(4, 5, roster);
    state.floorObjectives[1] = Objective{ObjectiveType::Hold, 5, 5};
    Sortie sortie;
    sortie.number = ++state.incursionCount;
    sortie.partyIndex = 0;
    sortie.floor = 1;
    sortie.leftAt = 0;
    sortie.estimate = estimateMinutes(std::nullopt);
    sortie.seed = 12345;
    state.sorties.push_back(sortie);
    state.lastSeen = 1;
    saveGame("save.txt", state, roster, barracks, camp);
}

static void due()
{
    const std::string out = play({""}, {}, writeDue);
    endedIn(out, "due", "=== Sortie 1: Party 1, floor 1 ===", 1);

    Loaded saved;
    if (!loadClosed(saved, "due"))
        return;
    check(saved.state.sorties.empty(), "due: the save still has the sortie out");
    const Unit &edric = saved.roster.findUnitById(5);
    check(edric.getLevel() > 1 || edric.getExperience() > 0, "due: the save does not have the camp's tick");
    checkCorvinRested(saved, "due");
}

static void odds()
{
    const std::string out = play({"4\n2\n3\n"});
    endedIn(out, "odds", "Send them up to floor 1? [1] Yes  [2] No", 1);
    check(count(out, "=== The Tower ===") == 1, "odds: the tower submenu came back, so the question was answered");

    Loaded saved;
    if (!loadClosed(saved, "odds"))
        return;
    check(saved.state.floorObjectives.count(1) == 1,
          "odds: the scout's odds were shown, but the save has no objective for floor 1");
}

static void nobody()
{
    const std::string out = play({"4\n2\n99\n"});
    endedIn(out, "nobody", "=== The Tower ===", 2);
    check(count(out, "No one by that id is on the roster.") == 1, "nobody: id 99 was not refused");

    Loaded saved;
    if (!loadClosed(saved, "nobody"))
        return;
    check(saved.state.floorObjectives.empty(), "nobody: a refused scout rolled an objective");
}

// The start save with floor 1 rolled already, as a scout before would have left it.
static const Objective KEPT{ObjectiveType::Retrieve, 7, 0};

static void writeKept()
{
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
    loadGame("save.txt", state, roster, barracks, camp);
    state.floorObjectives[1] = KEPT;
    saveGame("save.txt", state, roster, barracks, camp);
}

static bool hasKept(const Loaded &saved)
{
    const auto found = saved.state.floorObjectives.find(1);
    return found != saved.state.floorObjectives.end() && found->second.type == KEPT.type
           && found->second.difficulty == KEPT.difficulty && found->second.rounds == KEPT.rounds;
}

static void kept()
{
    Loaded asked;
    bool askedLoaded = false;
    const std::string out = play({"4\n2\n3\n", "2\n"},
                                 [&] {
                                     loadGame("save.txt", asked.state, asked.roster, asked.barracks, asked.camp);
                                     askedLoaded = true;
                                 },
                                 writeKept);
    endedIn(out, "kept", "Send them up to floor 1? [1] Yes  [2] No", 1);
    check(count(out, "=== The Tower ===") == 2, "kept: the tower submenu did not come back after the no");

    check(askedLoaded && hasKept(asked), "kept: floor 1 was rolled already, and the save at the question has it rolled again");
    Loaded saved;
    if (!loadClosed(saved, "kept"))
        return;
    check(hasKept(saved), "kept: floor 1 was rolled already, and the save after the no has it rolled again");
}

// When the sortie written by writeTowerDue is due, in real seconds; set when it is written.
static long long towerDueAt = 0;

// The start save, and on top of it, as writeDue: Edric under Dagny, and Party 1 up floor 1 -- but due
// two seconds from now, not long ago. Since 6c-3b a sortie lasts what its steps and the march take: a
// Hold of 5 rounds that nobody is hurt in is the march up, 5 rounds and the march down (returnAt in
// Incursion.cpp). At scale 1 a game second is a real one: the clock is put two seconds short of it, and
// was last seen now.
static void writeTowerDue()
{
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
    loadGame("save.txt", state, roster, barracks, camp);
    camp.assignTrainee(4, 5, roster);
    state.floorObjectives[1] = Objective{ObjectiveType::Hold, 5, 5};
    Sortie sortie;
    sortie.number = ++state.incursionCount;
    sortie.partyIndex = 0;
    sortie.floor = 1;
    towerDueAt = nowSeconds() + 2;
    sortie.leftAt = 0;
    sortie.estimate = estimateMinutes(std::nullopt);
    sortie.seed = 12345;
    state.sorties.push_back(sortie);
    state.scale = 1;
    state.lastSeen = towerDueAt - 2;
    state.clock = 60LL * (MARCH_MINUTES + 5 * STEP_MINUTES + MARCH_MINUTES) - 2;
    saveGame("save.txt", state, roster, barracks, camp);
}

static void tower()
{
    const std::string heading = "=== Sortie 1: Party 1, floor 1 ===";
    const std::string out = play({"4\n", "6\n1\n1\n"}, [] {
        while (nowSeconds() <= towerDueAt) // one second past it, so no rounding can keep them up there
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }, writeTowerDue);
    endedIn(out, "tower", heading, 1);
    check(count(out, "Sortie 1: Party 1 went up to floor 1.") == 1,
          "tower: the main menu did not list Party 1 as out, so they were back too soon");
    check(count(out, "=== The Tower ===") == 2, "tower: the tower submenu was not shown twice");
    check(out.find(heading) != std::string::npos && out.find(heading) > out.find("=== The Tower ==="),
          "tower: the return was not told inside the tower submenu");
    check(count(out, "Party 1 is already in the tower.") == 0,
          "tower: Party 1 was back, and the tower still had them in it");

    Loaded saved;
    if (!loadClosed(saved, "tower"))
        return;
    check(saved.state.sorties.empty(), "tower: the save still has the sortie out");
    const Unit &edric = saved.roster.findUnitById(5);
    check(edric.getLevel() > 1 || edric.getExperience() > 0, "tower: the save does not have the camp's tick");
    checkCorvinRested(saved, "tower");
}

// When the save written by writeMend was written, in real seconds.
static long long mendWrittenAt = 0;

// The start save at scale 1000, seen now, and Anselm (Party 1) at 40/100.
static void writeMend()
{
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
    loadGame("save.txt", state, roster, barracks, camp);
    roster.findUnitById(1).setStats(Stats(40, 100, 10, 10));
    state.scale = 1000;
    mendWrittenAt = nowSeconds();
    state.lastSeen = mendWrittenAt;
    saveGame("save.txt", state, roster, barracks, camp);
}

// Three real seconds past the save, three thousand game seconds: four HP and more.
static void waitThreeSeconds()
{
    while (nowSeconds() < mendWrittenAt + 3)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
}

static const long long REST_PERIOD = 60LL * REST_MINUTES_PER_HP;

static void mend()
{
    const std::string out = play({"4\n", "1\n1\n"}, waitThreeSeconds, writeMend);
    endedIn(out, "mend", "Send them in? [1] Yes  [2] Hold back", 1);

    Loaded saved;
    if (!loadClosed(saved, "mend"))
        return;
    check(saved.state.sorties.empty(), "mend: the save has the party out, so the question was answered");
    check(saved.state.rested >= 3000,
          "mend: the save has rest counted to " + std::to_string(saved.state.rested)
              + ", not past the three seconds spent at the tower's prompt");
    const long long anselm = std::min(100LL, 40 + saved.state.rested / REST_PERIOD);
    check(saved.roster.findUnitById(1).getStats().getHealth() == anselm,
          "mend: the save has Anselm at " + std::to_string(saved.roster.findUnitById(1).getStats().getHealth())
              + ", not " + std::to_string(anselm));
    const std::string dialogue = out.substr(std::min(out.size(), out.rfind("Which party?")));
    check(dialogue.find("HP " + std::to_string(anselm) + "/100") != std::string::npos,
          "mend: the dialogue does not show Anselm at " + std::to_string(anselm) + "/100");
}

static void looked()
{
    const std::string out = play({"4\n", "2\n3\n"}, waitThreeSeconds, writeMend);
    endedIn(out, "looked", "Send them up to floor 1? [1] Yes  [2] No", 1);

    Loaded saved;
    if (!loadClosed(saved, "looked"))
        return;
    check(saved.state.rested >= 3000,
          "looked: the save has rest counted to " + std::to_string(saved.state.rested)
              + ", not past the three seconds spent at the tower's prompt");
    const long long corvin = std::min(100LL, 5 + saved.state.rested / REST_PERIOD);
    check(saved.roster.contains(3) && saved.roster.findUnitById(3).getStats().getHealth() == corvin,
          "looked: the save does not have Corvin at " + std::to_string(corvin));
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
    unsaved();
    join();
    dismiss();
    due();
    odds();
    nobody();
    kept();
    tower();
    mend();
    looked();

    std::cout << (failures == 0 ? "PASS" : "FAIL") << std::endl;
    return failures == 0 ? 0 : 1;
}
