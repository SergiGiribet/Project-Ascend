// Two parties in the tower at once (2d-6). NOT part of the game build (tasks.json compiles main.cpp
// and src/*.cpp only); it builds its own worlds in memory and writes its saves next to itself, never
// to app/save.txt. From the repo root, with build/ (ignored by git) as the scratch directory:
//
//   mkdir -p build/two_parties && cp -r app/resources build/two_parties/
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/two_parties.cpp app/src/*.cpp -o build/two_parties/two_parties
//   (cd build/two_parties && ./two_parties)
//
// Exit 0 and "PASS" is the pass.
//
// The rule: a sortie gets its number when the player sends it, and everything that speaks of that
// sortie says that number, whoever else is out and whoever is back first. Reading the global counter
// instead gives the same answer with one party out and the wrong one with two, so nothing that plays
// a single sortie (equivalence.cpp) can tell them apart.
//
// Five scenarios, each must hold:
//   1. holding back  -- saying no, or sending an empty party, does not use up a number; saying yes
//                       says it: "A sets out. Sortie 7.".
//   2. died fighting -- sortie 7 is long and 8 short, so 8 is back first with the counter already
//                       past 7. The waiting list, each heading and each grave carry its own number. Here the floor
//                       kills them (hurt).
//   3. died leaving  -- the same, with the floor taken and the death on the way out (clearFloor).
//   4. order         -- back at the same moment, the lower number is told first even if the list
//                       holds it second; back at different moments, the earlier one is, whatever
//                       its number.
//   5. old save      -- a save from before sorties had a number gives them the next ones in the order
//                       of the list, the same ones every time it is loaded, and they survive a save.
//   6. the camp      -- both back in one catchUp, each return followed by its own tick of the camp,
//                       after the line that says two came back (the run's first call, 6c-3c).
//                       A tick that tells something ends that return's block, under a blank line and
//                       "=== Meanwhile, at the training camp ==="; a quiet one (an empty camp, or
//                       nobody levels up and nothing goes wrong) prints no heading at all.
#include "Incursion.h"
#include "SaveGame.h"
#include "Utils.h"

#include <fstream>
#include <iostream>
#include <sstream>

static int failures = 0;

static void check(bool ok, const std::string &what)
{
    if (!ok)
    {
        std::cout << "  FAIL: " << what << std::endl;
        ++failures;
    }
}

// Runs fn with std::cin reading `input`, and returns what it wrote to std::cout.
template <typename F>
static std::string listen(const std::string &input, F fn)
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
    check(error.empty(), "it throws: " + error);
    return sink.str();
}

static bool has(const std::string &text, const std::string &what)
{
    return text.find(what) != std::string::npos;
}

// The heading the return opens with. Sortie 7 is always party A's and 8 party B's.
static std::string heading(int number, int floor)
{
    return "=== Sortie " + std::to_string(number) + ": " + (number == 7 ? "A" : "B") + ", floor "
           + std::to_string(floor) + " ===";
}

// Anselm alone in party 0 and Berta alone in party 1, both on 1 HP: any wound kills. Six sorties
// have already been sent, and floor 3 is the record, so every floor up to 4 can be picked.
struct World
{
    GameState state;
    Roster roster;
    std::vector<Postings::Moved> moved; // fromSave wants it; with nothing to repair it stays empty
    Postings postings = Postings::fromSave(Barracks(), TrainingCamp(), state, moved);

    explicit World(int strength)
    {
        const char *names[] = {"Anselm", "Berta"};
        for (int i = 0; i < 2; ++i)
        {
            Unit unit(i + 1);
            unit.setName(names[i]);
            unit.setStats(Stats(1, 100, strength, strength));
            roster.addUnit(unit);
            postings.assignToParty(i + 1, postings.createParty(i == 0 ? "A" : "B"), roster);
        }
        state.incursionCount = 6;
        state.highestFloor = 3;
        for (int floor = 1; floor <= 4; ++floor)
            state.floorObjectives[floor] = Objective{ObjectiveType::Hold, 60, 3};
    }

    // Sends a party the way main.cpp does, answering launchSortie's two questions.
    void send(int party, int floor, std::mt19937 &rng)
    {
        std::optional<Sortie> sortie;
        listen(std::to_string(floor) + "\n1\n", [&] {
            sortie = launchSortie(party, postings.barracks().at(party), roster, state, rng, nowSeconds);
        });
        check(sortie.has_value(), "the party did not set out");
        if (sortie)
            state.sorties.push_back(*sortie);
    }
};

static void holdingBack()
{
    World world(50);
    std::mt19937 rng(1);
    const Team &team = world.postings.barracks().at(0);

    std::optional<Sortie> sortie;
    const std::string no = listen("1\n2\n", [&] { sortie = launchSortie(0, team, world.roster, world.state, rng, nowSeconds); });
    check(!sortie, "they set out after the player said no");
    check(!has(no, "sets out"), "saying no still says they set out");
    check(world.state.incursionCount == 6, "saying no used up a number");

    const Team nobody("Nobody");
    const std::string empty = listen("1\n1\n", [&] { sortie = launchSortie(0, nobody, world.roster, world.state, rng, nowSeconds); });
    check(!has(empty, "sets out"), "an empty party is said to set out");
    check(!sortie, "an empty party set out");
    check(world.state.incursionCount == 6, "an empty party used up a number");

    const std::string yes = listen("1\n1\n", [&] { sortie = launchSortie(0, team, world.roster, world.state, rng, nowSeconds); });
    check(sortie && sortie->number == 7, "the first one to leave is not sortie 7");
    check(has(yes, "A sets out. Sortie 7.\n"), "setting out does not say \"A sets out. Sortie 7.\"");
    check(world.state.incursionCount == 7, "the counter is not at the last sortie sent");
}

// Sends 7 far up and 8 next door, lets 8 be back first, and checks who says which number. With
// strength 1 the floor kills them on the first round; with 500 it never touches them and only the
// way out can, so each call reaches one of the two places a grave is dug.
static void sevenAndEight(int strength, const std::vector<Encounter> &encounters,
                          const std::vector<Injury> &injuries)
{
    const int SEEDS = 300;
    int headingsWrong = 0, gravesWrong = 0, early = 0, spent = 0, waitingWrong = 0;
    int gravesOfSeven = 0, gravesOfEight = 0;
    for (unsigned seed = 0; seed < SEEDS; ++seed)
    {
        World world(strength);
        GameState &state = world.state;
        // Since 6c-3b a sortie's length is its steps, not its floor: 7 holds for eight rounds, 8 for one.
        state.floorObjectives[4].rounds = 8;
        state.floorObjectives[1].rounds = 1;
        std::mt19937 rng(seed);
        world.send(0, 4, rng); // 7: the last round at 4:30 at the earliest; wiped, told at 3:30 or later
        world.send(1, 1, rng); // 8: back by 2:00, wiped or not
        if (state.sorties.size() != 2)
            return; // already reported by send
        for (Sortie &s : state.sorties)
            s.leftAt -= 150 * 60; // two and a half game hours ago
        // Both out: the waiting list gives each its own number, not the last one sent.
        const std::string waiting = listen("", [&] { printSorties(state, world.postings.barracks()); });
        // What follows the floor is waitLineOf's (8, two and a half hours out on a short floor, may
        // already be late): only the number is this test's.
        if (!has(waiting, "  Sortie 7: A went up to floor 4. ")
            || !has(waiting, "  Sortie 8: B went up to floor 1. "))
            ++waitingWrong;

        const std::string first = listen("", [&] {
            catchUp(world.postings, world.roster, state, encounters, injuries, rng, nowSeconds);
        });
        if (state.sorties.size() != 1)
            ++early;
        else
        {
            state.sorties.at(0).leftAt = 0;
            // And rest back with it: nothing at home rests past an event still pending (6c-4), and 7's
            // return has just been moved to before the clock.
            state.rested = 0;
        }
        const std::string second = listen("", [&] {
            catchUp(world.postings, world.roster, state, encounters, injuries, rng, nowSeconds);
        });

        if (!has(first, heading(8, 1)) || !has(second, heading(7, 4)))
            ++headingsWrong;
        for (const DeathRecord &d : state.necropolis.records())
        {
            const bool seven = d.name == "Anselm";
            ++(seven ? gravesOfSeven : gravesOfEight);
            if (d.turn != (seven ? 7 : 8))
                ++gravesWrong;
        }
        if (state.incursionCount != 8)
            ++spent;
    }
    const std::string of = " of " + std::to_string(SEEDS);
    check(early == 0, "7 was not still out when 8 came back, in " + std::to_string(early) + of);
    check(headingsWrong == 0, "a heading has the wrong number in " + std::to_string(headingsWrong) + of);
    check(waitingWrong == 0, "the waiting list has the wrong number in " + std::to_string(waitingWrong) + of);
    check(gravesWrong == 0, std::to_string(gravesWrong) + " graves have the wrong number");
    check(spent == 0, "coming back moved the counter in " + std::to_string(spent) + of);
    check(gravesOfSeven > 0 && gravesOfEight > 0, "one of the two never dies, the case is not exercised");
    std::cout << "  " << gravesOfSeven << " graves from sortie 7, " << gravesOfEight << " from 8, in "
              << SEEDS << " seeds" << std::endl;
}

// Both due in the same call, with 8 ahead of 7 in the list. `eightLeft` is when 8 left; 7 left at
// second 1000 and both go to the same floor, so whoever left first is back first. Strong enough that
// the floor never touches them: since 6c-3b, a wound on the way would make the way down longer.
static std::string bothDue(long long eightLeft, const std::vector<Encounter> &encounters,
                           const std::vector<Injury> &injuries)
{
    World world(500);
    for (int number : {8, 7})
    {
        Sortie sortie;
        sortie.number = number;
        sortie.partyIndex = number - 7;
        sortie.floor = 2;
        sortie.leftAt = number == 7 ? 1000 : eightLeft;
        sortie.seed = static_cast<unsigned int>(number);
        world.state.sorties.push_back(sortie);
    }
    std::mt19937 rng(1);
    return listen("", [&] {
        catchUp(world.postings, world.roster, world.state, encounters, injuries, rng, nowSeconds);
    });
}

static void order(const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries)
{
    const std::string seven = heading(7, 2), eight = heading(8, 2);

    const std::string tie = bothDue(1000, encounters, injuries);
    check(has(tie, seven) && has(tie, eight), "one of the two is not told");
    check(tie.find(seven) < tie.find(eight), "back at the same moment, 8 is told before 7");

    const std::string apart = bothDue(999, encounters, injuries);
    check(has(apart, seven) && has(apart, eight), "one of the two is not told");
    check(apart.find(eight) < apart.find(seven), "8 was back a second before 7 and is told after it");
}

// As the game wrote it before sorties had a number: six have come back, two are still out.
static const char *const OLD_SAVE = R"(version 1
essence 25
lastSeen 0
highestFloor 3
incursionCount 6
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
name A
members 1

[party]
name B
members 2

[camp]
slots 1

[sortie]
party 1
floor 2
departed 1000
seed 11

[sortie]
party 0
floor 3
departed 2000
seed 12
)";

static void checkNumbers(const std::string &path, const std::string &when)
{
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
    bool found = false;
    listen("", [&] { found = loadGame(path, state, roster, barracks, camp); });
    check(found, when + ": the save did not load");
    check(state.sorties.size() == 2, when + ": there are not two sorties");
    if (state.sorties.size() != 2)
        return;
    // Party 1 is first in the list: the numbers follow the list, not the parties.
    check(state.sorties[0].partyIndex == 1 && state.sorties[0].number == 7,
          when + ": the first of the list is " + std::to_string(state.sorties[0].number) + ", not 7");
    check(state.sorties[1].partyIndex == 0 && state.sorties[1].number == 8,
          when + ": the second of the list is " + std::to_string(state.sorties[1].number) + ", not 8");
    check(state.incursionCount == 8, when + ": the counter is at "
          + std::to_string(state.incursionCount) + ", not 8");
    saveGame("resaved.txt", state, roster, barracks, camp);
}

static const std::string CAMP_HEADING = "=== Meanwhile, at the training camp ===";

// Whether a line is the camp's: what TrainingCamp::tick tells, and nothing in a return says.
static bool campLine(const std::string &line)
{
    return (line.find(" under ") != std::string::npos && line.find("'s drills.") != std::string::npos)
           || line.find(" is maimed in a training accident -- now ") != std::string::npos
           || line.find(" takes a hard knock at the drills, but shakes it off.") != std::string::npos;
}

// 6. Corvin trains Dalla. Dalla starts 1 XP short of level 2 (the first tick levels her up, the
//    second rarely has anything to say) or at 0 (rarely anything), or the camp is empty.
static void camp(const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries)
{
    const int SEEDS = 300;
    int told = 0, quiet = 0, mixed = 0, wrong = 0, notTwo = 0;
    for (unsigned seed = 0; seed < SEEDS; ++seed)
    {
        World world(50);
        if (seed % 3 != 0)
        {
            const char *names[] = {"Corvin", "Dalla"};
            for (int id : {3, 4})
            {
                Unit unit(id);
                unit.setName(names[id - 3]);
                unit.setStats(Stats(100, 100, 10, 10));
                world.roster.addUnit(unit);
            }
            if (seed % 3 == 1)
                world.roster.findUnitById(4).addExperience(99);
            world.postings.addTrainer(3, world.roster);
            world.postings.assignTrainee(3, 4, world.roster);
        }
        for (int number : {7, 8})
        {
            Sortie sortie;
            sortie.number = number;
            sortie.partyIndex = number - 7;
            sortie.floor = 2;
            sortie.leftAt = number == 7 ? 1000 : 2000;
            sortie.seed = seed * 2 + static_cast<unsigned int>(number);
            world.state.sorties.push_back(sortie);
        }
        std::mt19937 rng(seed);
        const std::string said = listen("", [&] {
            catchUp(world.postings, world.roster, world.state, encounters, injuries, rng, nowSeconds);
        });
        // The run's first call, with two back: the line that says so comes first, then the returns.
        const std::string away = "\nWhile you were away, 2 sorties came to an end.\n";
        if (said.compare(0, away.size(), away) != 0)
        {
            ++wrong;
            continue;
        }
        const std::string out = said.substr(away.size());

        std::vector<size_t> starts;
        for (size_t at = out.find("\n=== Sortie "); at != std::string::npos; at = out.find("\n=== Sortie ", at + 1))
            starts.push_back(at);
        if (starts.size() != 2)
        {
            ++notTwo;
            continue;
        }
        // Each tick comes after its own return: nothing before 7's, and Dalla's level, from the first
        // tick, inside 7's block.
        if (starts[0] != 0)
            ++wrong;
        if (seed % 3 == 1
            && out.substr(0, starts[1]).find("  Dalla reaches level 2 under Corvin's drills.\n") == std::string::npos)
            ++wrong;
        starts.push_back(out.size());
        bool saidSomething[2] = {false, false};
        for (int b = 0; b < 2; ++b)
        {
            const std::string block = out.substr(starts[b], starts[b + 1] - starts[b]);
            std::string lines, line;
            std::istringstream in(block);
            while (std::getline(in, line))
                if (campLine(line))
                    lines += line + "\n";
            size_t headings = 0;
            for (size_t at = block.find(CAMP_HEADING); at != std::string::npos; at = block.find(CAMP_HEADING, at + 1))
                ++headings;
            if (lines.empty())
            {
                ++quiet;
                if (headings != 0)
                    ++wrong;
                continue;
            }
            ++told;
            saidSomething[b] = true;
            // The block ends with the heading, a blank line above it and not two, and the camp's lines.
            const std::string tail = "\n\n" + CAMP_HEADING + "\n" + lines;
            const bool ends = block.size() > tail.size()
                              && block.compare(block.size() - tail.size(), tail.size(), tail) == 0
                              && block[block.size() - tail.size() - 1] != '\n';
            bool indented = true;
            std::istringstream each(lines);
            while (std::getline(each, line))
                indented = indented && line.compare(0, 2, "  ") == 0 && line[2] != ' ';
            if (headings != 1 || !ends || !indented)
                ++wrong;
        }
        if (saidSomething[0] != saidSomething[1])
            ++mixed;
        if (out.find("\n\n\n") != std::string::npos)
            ++wrong;
    }
    check(notTwo == 0, "both did not come back in one catchUp, in " + std::to_string(notTwo) + " seeds");
    check(wrong == 0, "the camp's heading is wrong in " + std::to_string(wrong) + " places");
    check(told > 0, "the camp never had anything to tell: the case is not reached");
    check(quiet > 0, "the camp always had something to tell: the quiet case is not reached");
    check(mixed > 0, "no catchUp had one tick that told something and one that did not");
    std::cout << "  " << told << " ticks that told something, " << quiet << " quiet, " << mixed
              << " catchUps with one of each, in " << SEEDS << " seeds" << std::endl;
}

static void oldSave()
{
    std::ofstream("old.txt") << OLD_SAVE;
    checkNumbers("old.txt", "first load");
    checkNumbers("old.txt", "second load");
    checkNumbers("resaved.txt", "saved and loaded again");
}

int main()
{
    const std::vector<Encounter> encounters = loadEncounters("resources/encounters.txt");
    const std::vector<Injury> injuries = loadInjuries("resources/injuries.txt");

    std::cout << "1. holding back" << std::endl;
    holdingBack();
    std::cout << "2. died fighting" << std::endl;
    sevenAndEight(1, encounters, injuries);
    std::cout << "3. died leaving" << std::endl;
    sevenAndEight(500, encounters, injuries);
    std::cout << "4. order" << std::endl;
    order(encounters, injuries);
    std::cout << "5. old save" << std::endl;
    oldSave();
    std::cout << "6. the camp" << std::endl;
    camp(encounters, injuries);

    if (failures > 0)
    {
        std::cout << "FAIL (" << failures << ")" << std::endl;
        return 1;
    }
    std::cout << "PASS" << std::endl;
    return 0;
}
