// While a party is in the tower, home stays as it was. NOT part of the game build (tasks.json compiles
// main.cpp and src/*.cpp only); it builds its own worlds in memory and writes its saves next to
// itself, never to app/save.txt. From the repo root, with build/ (ignored by git) as the scratch
// directory:
//
//   mkdir -p build/sortie_away && cp -r app/resources build/sortie_away/
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/sortie_away.cpp app/src/*.cpp -o build/sortie_away/sortie_away
//   (cd build/sortie_away && ./sortie_away)
//
// Exit 0 and "PASS" is the pass.
//
// The rule (decided 2026-12-16): the base stays fully playable while parties are in the tower, and
// what happens up there -- deaths, essence, wounds, experience -- reaches home when the party is
// back. Until then a unit that fell is still on the roster and in every count.
//
// Four scenarios, each must hold:
//   1. no free place -- a death halfway through a floor does not open a free summoning: the roster
//                       still counts the dead until the party is back, and then it does not.
//   2. once          -- nothing reaches home before returnSortie, and returnSortie brings all of it,
//                       once: the essence the floor paid, a grave per fall line in the chronicle, the
//                       dead off the roster and out of the party, the survivors' experience.
//   3. graves        -- inscribed in the order they fell, each with the traits the unit had when it
//                       fell, not the ones it left with.
//   4. old save      -- a save from before a sortie carried its party, with a sortie on its floor and
//                       one of its party already in the Necropolis, loads and plays on: nothing reaches
//                       home before the party is back, and nobody is buried twice. And a sortie from
//                       such a save that has not entered plays exactly like one made in memory.
//
// It reads what happened up there from the chronicle, and the party up there through upThere(), so
// the same file compiles against sources from before the sortie carried a copy of its party: there it
// fails on what changed, not on the build.
#include "Incursion.h"
#include "SaveGame.h"
#include "Utils.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <map>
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

// Runs fn with std::cout swallowed and returns what it wrote.
template <typename F>
static std::string quietly(F fn)
{
    std::streambuf *old = std::cout.rdbuf();
    std::ostringstream sink;
    std::cout.rdbuf(sink.rdbuf());
    fn();
    std::cout.rdbuf(old);
    return sink.str();
}

static std::vector<Unit> atHome(const Team &team, const Roster &roster)
{
    std::vector<Unit> party;
    for (int id : team.getMembersIds())
        party.push_back(roster.findUnitById(id));
    return party;
}

// The party as it stands up there: the sortie's own copy once it carries one, and the party at home
// before it does -- and always, in sources from before Sortie had a copy, which played the steps on the
// roster. The int and the long make the first the better match when it compiles.
template <typename S>
static auto upThere(const S &s, const Team &team, const Roster &roster, int)
    -> decltype(s.climbers, s.fallen, std::vector<Unit>())
{
    if (s.climbers.empty() && s.fallen.empty())
        return atHome(team, roster);
    return s.climbers;
}

template <typename S>
static std::vector<Unit> upThere(const S &, const Team &team, const Roster &roster, long)
{
    return atHome(team, roster);
}

// Who fell, in the order the chronicle tells it. Every fall line starts with the name, and no name in
// this test has a space or a comma in it.
static std::vector<std::string> fallen(const std::string &chronicle)
{
    std::vector<std::string> names;
    std::istringstream text(chronicle);
    std::string line;
    while (std::getline(text, line))
        if (line.find(" falls on floor ") != std::string::npos)
            names.push_back(line.substr(2, line.find_first_of(" ,", 2) - 2));
    return names;
}

// The essence a Retrieve brought out beyond its objective, from the chronicle; 0 if none.
static int extraEssence(const std::string &chronicle)
{
    const std::string said = "They come out with more than they came for: ";
    const size_t at = chronicle.find(said);
    return at == std::string::npos ? 0 : std::stoi(chronicle.substr(at + said.size()));
}

static std::string describe(const Unit &u)
{
    std::ostringstream out;
    out << u.getId() << " " << u.getName() << " lv" << u.getLevel() << " xp" << u.getExperience() << " hp"
        << u.getStats().getHealth() << "/" << u.getStats().getMaxHealth() << " str" << u.getStats().getStrength()
        << " con" << u.getStats().getConstitution() << " |";
    for (const std::string &s : u.getSkills())
        out << " " << s;
    out << " |";
    for (const Injury &i : u.getInjuries())
        out << " " << i.name;
    return out.str();
}

// Everything home knows: the roster unit by unit, the graves, the essence, the record and the party.
static std::string home(const Roster &roster, const Team &team, const GameState &state)
{
    std::ostringstream out;
    for (const Unit &u : roster.units())
        out << describe(u) << "\n";
    for (const DeathRecord &d : state.necropolis.records())
    {
        out << "grave " << d.name << " " << d.floorDied << " " << d.turn << " " << d.cause << " |";
        for (const std::string &s : d.skills)
            out << " " << s;
        out << "\n";
    }
    out << "essence " << state.essence << " record " << state.highestFloor << " party";
    for (int id : team.getMembersIds())
        out << " " << id;
    out << "\n";
    return out.str();
}

static Unit makeUnit(int id, const std::string &name, int hp, int strength,
                     const std::vector<std::string> &traits)
{
    Unit unit(id);
    unit.setName(name);
    unit.setStats(Stats(hp, 100, strength, strength));
    for (const std::string &t : traits)
        unit.addSkill(t);
    return unit;
}

// A roster of five, as main.cpp counts its free summonings: Home stays, the other four may climb.
struct World
{
    GameState state;
    Roster roster;
    Barracks barracks;

    World(const std::vector<Unit> &climbers, ObjectiveType type, int difficulty, int floor, unsigned seed)
    {
        roster.addUnit(makeUnit(1, "Home", 100, 10, {}));
        const int party = barracks.create("P");
        for (const Unit &u : climbers)
        {
            roster.addUnit(u);
            barracks.assign(u.getId(), party, roster);
        }
        const bool counted = type == ObjectiveType::Hold || type == ObjectiveType::Rescue;
        state.floorObjectives[floor] = Objective{type, difficulty, counted ? 5 : 0};
        state.incursionCount = 6;
        Sortie sortie;
        sortie.number = ++state.incursionCount;
        sortie.partyIndex = party;
        sortie.floor = floor;
        sortie.seed = seed;
        state.sorties.push_back(sortie);
    }

    Sortie &sortie() { return state.sorties.at(0); }
    Team &party() { return barracks.at(0); }

    StepResult step(const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries)
    {
        return advanceSortie(sortie(), party(), roster, state, encounters, injuries);
    }
};

// What main.cpp offers for nothing: case 1 of the menu.
static int freeSlots(const Roster &roster)
{
    return std::max(0, 5 - roster.size());
}

static void noFreePlace(const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries)
{
    int reached = 0, opened = 0, wrongAfter = 0;
    for (unsigned seed = 0; seed < 300; ++seed)
    {
        // Four in the party, two of them on their last legs: somebody falls early and the rest go on.
        World world({makeUnit(2, "Aldo", 20, 30, {}), makeUnit(3, "Bea", 20, 30, {}),
                     makeUnit(4, "Ciro", 100, 30, {}), makeUnit(5, "Dina", 100, 30, {})},
                    ObjectiveType::Hold, 260, 3, seed);
        StepResult result = StepResult::Ongoing;
        bool seen = false;
        int calls = 0;
        while (result == StepResult::Ongoing && calls++ < 100)
        {
            result = world.step(encounters, injuries);
            if (!seen && result == StepResult::Ongoing && !fallen(world.sortie().chronicle).empty())
            {
                seen = true;
                ++reached;
                if (freeSlots(world.roster) != 0)
                    ++opened;
            }
        }
        const size_t dead = fallen(world.sortie().chronicle).size();
        quietly([&] { returnSortie(world.sortie(), result == StepResult::Cleared, world.party(), world.roster,
                                   world.state); });
        if (freeSlots(world.roster) != static_cast<int>(dead))
            ++wrongAfter;
    }
    check(reached > 0, "nobody fell with the floor still going, the case is not exercised");
    check(opened == 0, "a death halfway through a floor opened a free summoning in " + std::to_string(opened)
                           + " of " + std::to_string(reached));
    check(wrongAfter == 0, "once they were back, the free summonings did not match the dead in "
                               + std::to_string(wrongAfter) + " of 300");
    std::cout << "  " << reached << " of 300 with a death halfway through the floor" << std::endl;
}

static void once(const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries)
{
    const ObjectiveType types[] = {ObjectiveType::Slay, ObjectiveType::Hold, ObjectiveType::Retrieve,
                                   ObjectiveType::Rescue};
    const int FLOOR = 6;
    int cases = 0, cleared = 0, withDeath = 0, withExtra = 0, levelled = 0;
    int early = 0, essenceWrong = 0, gravesWrong = 0, rosterWrong = 0, xpWrong = 0, toldWrong = 0;
    for (ObjectiveType type : types)
        for (int difficulty : {120, 150, 180})
            for (unsigned seed = 0; seed < 60; ++seed)
            {
                World world({makeUnit(2, "Aldo", 40, 20, {"Greedy"}), makeUnit(3, "Bea", 100, 20, {"Reckless"}),
                             makeUnit(4, "Ciro", 70, 20, {"Curious", "Brave"})},
                            type, difficulty, FLOOR, seed);
                world.roster.findUnitById(4).setExperience(95); // one step from a level
                const std::string before = home(world.roster, world.party(), world.state);
                const std::vector<Unit> setOut = upThere(world.sortie(), world.party(), world.roster, 0);
                const int essenceBefore = world.state.essence;
                const size_t gravesBefore = world.state.necropolis.records().size();

                StepResult result = StepResult::Ongoing;
                int calls = 0;
                while (result == StepResult::Ongoing && calls++ < 100)
                    result = world.step(encounters, injuries);
                if (home(world.roster, world.party(), world.state) != before)
                    ++early;

                const bool taken = result == StepResult::Cleared;
                const std::string &chronicle = world.sortie().chronicle;
                const std::vector<std::string> dead = fallen(chronicle);
                const int extra = extraEssence(chronicle);
                const std::string told = quietly([&] {
                    returnSortie(world.sortie(), taken, world.party(), world.roster, world.state);
                });

                ++cases;
                if (taken) ++cleared;
                if (!dead.empty()) ++withDeath;
                if (extra > 0) ++withExtra;

                const int essence = essenceBefore + (taken ? FLOOR + extra : 0);
                if (world.state.essence != essence)
                    ++essenceWrong;
                if (told.find("Essence: " + std::to_string(essence) + "\n") == std::string::npos)
                    ++toldWrong;

                const std::vector<DeathRecord> &graves = world.state.necropolis.records();
                bool gravesOk = graves.size() == gravesBefore + dead.size();
                for (size_t i = 0; gravesOk && i < dead.size(); ++i)
                    gravesOk = graves[gravesBefore + i].name == dead[i];
                if (!gravesOk)
                    ++gravesWrong;

                // Who is left, on the roster and in the party, in the party's order; and each one's
                // experience is what they left with plus the floor's, once, if it was taken.
                std::vector<int> left;
                bool xpOk = true;
                for (const Unit &u : setOut)
                {
                    if (std::find(dead.begin(), dead.end(), u.getName()) != dead.end())
                        continue;
                    left.push_back(u.getId());
                    Unit expected = u;
                    if (taken && expected.addExperience(FLOOR * 10) > 0)
                        ++levelled;
                    if (!world.roster.contains(u.getId()))
                    {
                        xpOk = false;
                        continue;
                    }
                    const Unit &now = world.roster.findUnitById(u.getId());
                    xpOk = xpOk && now.getExperience() == expected.getExperience()
                           && now.getLevel() == expected.getLevel();
                }
                if (!xpOk)
                    ++xpWrong;
                if (world.party().getMembersIds() != left
                    || world.roster.size() != static_cast<int>(1 + left.size()))
                    ++rosterWrong;
            }
    const std::string of = " of " + std::to_string(cases);
    check(cleared > 0 && cleared < cases && withDeath > 0 && withExtra > 0 && levelled > 0,
          "a case is not exercised: " + std::to_string(cleared) + " taken, " + std::to_string(withDeath)
              + " with a death, " + std::to_string(withExtra) + " with extra essence, " + std::to_string(levelled)
              + " levels gained");
    check(early == 0, "home had changed before the party was back in " + std::to_string(early) + of);
    check(essenceWrong == 0, "the essence is wrong after the return in " + std::to_string(essenceWrong) + of);
    check(toldWrong == 0, "the closing lines tell another essence in " + std::to_string(toldWrong) + of);
    check(gravesWrong == 0, "the graves do not match the falls in " + std::to_string(gravesWrong) + of);
    check(rosterWrong == 0, "the roster or the party is wrong after the return in " + std::to_string(rosterWrong) + of);
    check(xpWrong == 0, "a survivor's experience is wrong after the return in " + std::to_string(xpWrong) + of);
    std::cout << "  " << cases << " sorties: " << cleared << " taken, " << withDeath << " with a death, "
              << withExtra << " with extra essence, " << levelled << " levels gained" << std::endl;
}

static void graves(const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries)
{
    int checked = 0, changed = 0, skipped = 0, early = 0, wrongOrder = 0, wrongTraits = 0, wrongFields = 0;
    for (unsigned seed = 0; seed < 1500; ++seed)
    {
        // Reckless and Boaster: an injury may swap them for Alert, so a grave can differ from departure.
        World world({makeUnit(2, "Aldo", 100, 12, {"Reckless", "Brave"}), makeUnit(3, "Bea", 100, 12, {"Boaster"}),
                     makeUnit(4, "Ciro", 100, 12, {"Reckless", "Boaster"}), makeUnit(5, "Dina", 100, 12, {"Boaster", "Greedy"})},
                    seed % 2 ? ObjectiveType::Hold : ObjectiveType::Slay, 150, 4, seed);
        std::map<std::string, std::vector<std::string>> departed;
        for (const Unit &u : upThere(world.sortie(), world.party(), world.roster, 0))
            departed[u.getName()] = u.getSkills();

        // For each unit that falls: the traits it had when the step that killed it began, unless that
        // same step also injured it -- then they are not known from outside, and it is not checked.
        std::map<std::string, std::vector<std::string>> atTheFall;
        StepResult result = StepResult::Ongoing;
        int calls = 0;
        while (result == StepResult::Ongoing && calls++ < 100)
        {
            const std::vector<Unit> before = upThere(world.sortie(), world.party(), world.roster, 0);
            const size_t told = world.sortie().chronicle.size();
            result = world.step(encounters, injuries);
            const std::string now = world.sortie().chronicle.substr(told);
            for (const std::string &name : fallen(now))
                for (const Unit &u : before)
                    if (u.getName() == name)
                    {
                        if (now.find(name + " carries the tower's mark") != std::string::npos
                            || now.find(name + " will never be whole again") != std::string::npos)
                            ++skipped;
                        else
                            atTheFall[name] = u.getSkills();
                    }
        }
        if (!world.state.necropolis.empty())
            ++early;

        quietly([&] { returnSortie(world.sortie(), result == StepResult::Cleared, world.party(), world.roster,
                                   world.state); });
        const std::vector<std::string> order = fallen(world.sortie().chronicle);
        const std::vector<DeathRecord> &records = world.state.necropolis.records();
        bool sameOrder = records.size() == order.size();
        for (size_t i = 0; sameOrder && i < order.size(); ++i)
            sameOrder = records[i].name == order[i];
        if (!sameOrder)
            ++wrongOrder;
        for (const DeathRecord &d : records)
        {
            if (d.floorDied != 4 || d.turn != 7)
                ++wrongFields;
            auto known = atTheFall.find(d.name);
            if (known == atTheFall.end())
                continue;
            ++checked;
            if (d.skills != known->second)
                ++wrongTraits;
            if (departed.at(d.name) != known->second)
                ++changed;
        }
    }
    check(checked > 0 && changed > 0, "no grave whose traits changed on the way, the case is not exercised ("
                                          + std::to_string(checked) + " graves, " + std::to_string(changed)
                                          + " changed)");
    check(early == 0, "graves were inscribed before the party was back in " + std::to_string(early) + " of 1500");
    check(wrongOrder == 0, "graves out of the order they fell in " + std::to_string(wrongOrder) + " of 1500");
    check(wrongTraits == 0, std::to_string(wrongTraits) + " graves without the traits of the moment they fell");
    check(wrongFields == 0, std::to_string(wrongFields) + " graves with the wrong floor or sortie");
    std::cout << "  " << checked << " graves checked, " << changed << " of them with traits the unit did not leave"
              << " with; " << skipped << " not checked (injured in the step that killed them)" << std::endl;
}

// As a build from before the sortie carried its party wrote it: sortie 7 is on floor 2, round 3 of a
// Hold it cannot win; Cass has already fallen there, so her grave is home and she is off the roster and
// the party. The rng line goes in between, as in save_roundtrip.
static const char *const OLD_MIDFLOOR_BEFORE_RNG = R"(version 1
essence 30
lastSeen 0
highestFloor 1
incursionCount 7
nextUnitId 4

[unit]
id 1
name Aldo
race 1
level 1
xp 0
hp 40
maxHp 100
str 10
con 10
history None.

[unit]
id 2
name Bea
race 1
level 1
xp 0
hp 100
maxHp 100
str 10
con 10
history None.

[death]
name Cass
floor 2
cause crushed, and by something patient
turn 7
skills Brave

[floor]
n 2
type 1
difficulty 500
rounds 4

[party]
name A
members 1

[party]
name B
members 2

[camp]
slots 1

[sortie]
number 7
party 0
floor 2
departed 0
seed 77
mission hold
round 3
failures 2
cause crushed, and by something patient
traitMod 0
lastLine the line buckles
)";

static const char *const OLD_MIDFLOOR_AFTER_RNG = R"(chronicle
chronicle === Sortie 7: floor 2 ===
chronicle
chronicle   Round 1: the line buckles.
chronicle   Cass falls on floor 2.
chronicle   Round 2: the line buckles.
)";

// The same build, a sortie sent and not entered: Aldo and Bea are party A, Cira is at home.
static const char *const OLD_WAITING = R"(version 1
essence 30
lastSeen 0
highestFloor 1
incursionCount 7
nextUnitId 4

[unit]
id 1
name Aldo
race 1
level 1
xp 0
hp 70
maxHp 100
str 30
con 30
history None.
skills Reckless

[unit]
id 2
name Bea
race 1
level 1
xp 0
hp 100
maxHp 100
str 30
con 30
history None.
skills Greedy

[unit]
id 3
name Cira
race 1
level 1
xp 0
hp 100
maxHp 100
str 10
con 10
history None.

[floor]
n 2
type 2
difficulty 120
rounds 0

[party]
name A
members 2,1

[camp]
slots 1

[sortie]
number 7
party 0
floor 2
departed 0
seed 91
)";

struct Loaded
{
    GameState state;
    Roster roster;
    std::vector<Postings::Moved> moved;
    Postings postings = Postings::fromSave(Barracks(), TrainingCamp(), state, moved);
};

static void load(const std::string &text, Loaded &world)
{
    std::ofstream("old.txt") << text;
    Barracks barracks;
    TrainingCamp camp;
    std::string error;
    try
    {
        check(loadGame("old.txt", world.state, world.roster, barracks, camp), "the old save did not load");
    }
    catch (const std::exception &e)
    {
        error = e.what();
    }
    check(error.empty(), "loading the old save throws: " + error);
    world.postings = Postings::fromSave(std::move(barracks), std::move(camp), world.state, world.moved);
}

// Plays the first sortie to its end and brings it back. Returns what the return printed.
static std::string playOut(GameState &state, Roster &roster, Postings &postings,
                           const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries,
                           std::string *homeBeforeReturn)
{
    Sortie &sortie = state.sorties.at(0);
    StepResult result = StepResult::Ongoing;
    int calls = 0;
    while (result == StepResult::Ongoing && calls++ < 100)
        result = advanceSortie(sortie, postings.party(sortie.partyIndex), roster, state, encounters, injuries);
    if (homeBeforeReturn)
        *homeBeforeReturn = home(roster, postings.party(sortie.partyIndex), state);
    return quietly([&] {
        returnSortie(sortie, result == StepResult::Cleared, postings.party(sortie.partyIndex), roster, state);
    });
}

static void oldSave(const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries)
{
    {
        std::mt19937 rng(77);
        rng.discard(23);
        std::ostringstream text;
        text << OLD_MIDFLOOR_BEFORE_RNG << "rng " << rng << "\n" << OLD_MIDFLOOR_AFTER_RNG;
        Loaded world;
        load(text.str(), world);
        if (world.state.sorties.size() != 1)
        {
            check(false, "the old save does not have its sortie");
            return;
        }
        const std::string loaded = home(world.roster, world.postings.party(0), world.state);
        std::string beforeReturn;
        playOut(world.state, world.roster, world.postings, encounters, injuries, &beforeReturn);
        check(beforeReturn == loaded, "home changed before the party was back");

        const std::vector<std::string> dead = fallen(world.state.sorties.at(0).chronicle);
        const std::vector<DeathRecord> &records = world.state.necropolis.records();
        check(!records.empty() && records[0].name == "Cass", "Cass is not the first grave any more");
        check(dead.size() >= 2 && dead[0] == "Cass", "the chronicle lost Cass, or Aldo never fell: the case is"
                                                     " not exercised");
        check(records.size() == dead.size(), "graves " + std::to_string(records.size()) + ", falls told "
                                                 + std::to_string(dead.size()) + ": somebody is buried twice or not at all");
        check(!world.roster.contains(1) && !world.roster.contains(3), "a dead unit is on the roster");
        check(world.roster.contains(2) && world.roster.findUnitById(2).getStats().getHealth() == 100,
              "Bea, at home, was touched");
        check(world.postings.party(0).getMembersIds().empty(), "party A still names somebody");
        check(world.state.essence == 30, "the essence moved on a floor that held them");
    }
    {
        // Loaded from the old file, and built in memory: the same sortie must play the same.
        Loaded fromFile;
        load(OLD_WAITING, fromFile);
        Loaded fresh;
        load(OLD_WAITING, fresh);
        fresh.state.sorties.clear();
        Sortie sortie;
        sortie.number = 7;
        sortie.partyIndex = 0;
        sortie.floor = 2;
        sortie.seed = 91;
        fresh.state.sorties.push_back(sortie);

        std::string homeFile, homeFresh;
        const std::string toldFile = playOut(fromFile.state, fromFile.roster, fromFile.postings, encounters,
                                             injuries, &homeFile);
        const std::string toldFresh = playOut(fresh.state, fresh.roster, fresh.postings, encounters, injuries,
                                              &homeFresh);
        check(toldFile == toldFresh, "an old sortie that had not entered is told differently");
        check(home(fromFile.roster, fromFile.postings.party(0), fromFile.state)
                  == home(fresh.roster, fresh.postings.party(0), fresh.state),
              "an old sortie that had not entered leaves another world behind");
        check(toldFile.find("=== Sortie 7: floor 2 ===") != std::string::npos, "the old sortie was not told");
    }
}

int main()
{
    const std::vector<Encounter> encounters = loadEncounters("resources/encounters.txt");
    const std::vector<Injury> injuries = loadInjuries("resources/injuries.txt");

    std::cout << "1. no free place" << std::endl;
    noFreePlace(encounters, injuries);
    std::cout << "2. once" << std::endl;
    once(encounters, injuries);
    std::cout << "3. graves" << std::endl;
    graves(encounters, injuries);
    std::cout << "4. old save" << std::endl;
    oldSave(encounters, injuries);

    if (failures > 0)
    {
        std::cout << "FAIL (" << failures << ")" << std::endl;
        return 1;
    }
    std::cout << "PASS" << std::endl;
    return 0;
}
