// Rest (6c-4, debated by the team on 2026-12-20 and accepted by Girquell the same day). NOT part of the
// game build (tasks.json compiles main.cpp and src/*.cpp only); it builds its own worlds in memory, and
// what it writes goes under rest_work/, in the folder it runs from -- never app/save.txt. Uses the real
// encounters and injuries, so it runs from a directory with resources/ in it. From the repo root, with
// build/ (ignored by git) as the scratch directory:
//
//   mkdir -p build/rest && cp -r app/resources build/rest/
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/rest.cpp app/src/*.cpp -o build/rest/rest
//   (cd build/rest && ./rest)
//
// Exit 0 and "PASS" is the pass.
//
// The bug: rest went with the returns, not with time. catchUp healed everyone at home in full each
// time a sortie came back, leaving out the party that had just come down: with one party, a wounded
// unit never mended at all, and with two it mended whole the second the other party was back.
//
// The rule: rest is a function of the game clock alone -- never of the returns, nor the steps, nor the
// calls to catchUp, nor when the game is opened. Everyone at home mends 1 HP every
// REST_MINUTES_PER_HP = 12 game minutes (5 HP an hour), in whole HP on one grid for everybody:
// between game seconds a and b a unit mends b/720 - a/720, never above its maximum. Those who come back
// rest from the moment they are back (returnAt), not from when the game hears of it; nobody rests in
// the tower; a party leaves with the health the dialogue printed. The grid is written here by hand,
// 720 seconds, so that the test says what the rule is rather than asking the code.
//
// It builds against the sources from before the rule, and fails there on what it checks, not on the
// build: it calls only what existed then, but for mendsAt, which it looks for (mendsAtIfAny) and fails
// on when it is not there.
//
// Scenarios:
//   1. foreign   -- Hazel, 40/100 at home, and Party 1 back from floor 1: Hazel has mended what the
//                   time from 0 to their return is worth, not her whole health.
//   2. alone     -- one party, Anselm in it at 40/100, looked at every 37 minutes until ten hours after
//                   they are back: what he came down with plus ten hours, 50 HP. Before, never.
//   3. late      -- the same, with the first look five hours after they are back: rest counts from
//                   returnAt, not from the call that hears of it.
//   4. two       -- two parties back in the same call: each rests from its own return, and Hazel at home
//                   from 0.
//   5. tower     -- Anselm, 40/100, on a long Hold while Party 2 comes back and the clock runs: at home
//                   he stays as he left, and the party copy does not mend either. Once back, from his
//                   return only.
//   6. ceiling   -- never above the maximum, and rest touches neither STR, CON, the maximum nor the
//                   permanent injuries.
//   7. printed   -- the party leaves with the health the dialogue printed, though the yes comes two
//                   hours after the last look, with a save and a load before it and another after it;
//                   home rests on from the last look.
//   8. rng       -- a call that only rests leaves home's rng where it was.
//   9. scale     -- at scale 10, an hour of real time is ten of rest: rest is in game time.
//  10. back      -- a computer clock wound back mends nothing, and the time it hid does not count later.
//  11. grid      -- the boundaries at the second, and on one grid for all: a look at game second 1000
//                   does not move where the next HP falls (1440), as it would with a count per call.
//  12. additive  -- 100 patterns of looks at random moments give, each, what one look at the end gives.
//  13. mends     -- mendsAt(u, rested) = (rested/720 + max - hp) * 720: a second before it the unit is not
//                   whole, at it it is.
//  14. migrate   -- a save from before rest was kept (version 4 here) counts it from the nearest event
//                   still pending, no later than the clock: QA's case -- Party 1 out six hours, the last
//                   look at five, Party 2 sent at 5:10 and saved -- gives no free rest from 0; and one
//                   with a sortie already over, back before the clock, loads and comes home without the
//                   rest overtaking the return.
//  15. knock     -- a knock at the camp, near the maximum, lands between the rest before the return and
//                   the rest after it: Edric, 95/100, is knocked as one who was whole all along (rest
//                   reached his maximum first), and looked at two hours later he is that plus two hours,
//                   whenever the look is.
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

static const std::string DIR = "rest_work/";
static const long long MIN = 60;
static const long long HOUR = 3600;
static const long long P = 720;     // the grid: one HP every 12 game minutes

// What a unit at home mends between game seconds a and b, before the cap.
static long long gain(long long a, long long b)
{
    return b / P - a / P;
}

static std::string str(long long n)
{
    return std::to_string(n);
}

// mendsAt is new with the rule. At the base it does not exist and this file must still build there, so
// it is looked for: the first overload exists only if mendsAt(u, rested) can be called.
template <typename U>
static auto mendsAtIfAny(const U &u, long long rested, int) -> decltype(mendsAt(u, rested))
{
    return mendsAt(u, rested);
}

template <typename U>
static long long mendsAtIfAny(const U &, long long, long)
{
    return -1;
}

// Runs fn with std::cin reading `input`; returns what it printed, and what it threw in `error`.
template <typename F>
static std::string captured(const std::string &input, F fn, std::string &error)
{
    std::streambuf *oldOut = std::cout.rdbuf();
    std::streambuf *oldIn = std::cin.rdbuf();
    std::ostringstream sink;
    std::istringstream source(input);
    std::cout.rdbuf(sink.rdbuf());
    std::cin.rdbuf(source.rdbuf());
    error.clear();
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
    return sink.str();
}

static long long realTime = 0;
static long long realClock() { return realTime; }

static std::string readAll(const std::string &path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// Floor 1 is a Hold of `rounds` rounds and floor 2 a Hold of one, both of difficulty 5, which units of
// STR and CON 500 always hold; the record is 1, so the dialogue asks which floor. The game clock starts
// at 0 at real second 1000. Units are added by hand, each with the health the scenario needs.
struct World
{
    GameState state;
    Roster roster;
    std::vector<Postings::Moved> moved;
    Postings postings = Postings::fromSave(Barracks(), TrainingCamp(), state, moved);
    std::vector<Encounter> encounters = loadEncounters("resources/encounters.txt");
    std::vector<Injury> injuries = loadInjuries("resources/injuries.txt");
    std::mt19937 rng{1};
    std::string printed;    // everything catchUp has printed, in order

    explicit World(int rounds = 3, int scale = 1)
    {
        state.floorObjectives[1] = Objective{ObjectiveType::Hold, 5, rounds};
        state.floorObjectives[2] = Objective{ObjectiveType::Hold, 5, 1};
        state.highestFloor = 1;
        state.scale = scale;
        state.lastSeen = 1000;
    }

    void unit(int id, const std::string &name, int health, int maxHealth = 100)
    {
        Unit u(id);
        u.setName(name);
        u.setStats(Stats(health, maxHealth, 500, 500));
        roster.addUnit(u);
        state.nextUnitId = std::max(state.nextUnitId, id + 1);
    }

    int party(const std::string &name, const std::vector<int> &ids)
    {
        const int index = postings.createParty(name);
        for (int id : ids)
            postings.assignToParty(id, index, roster);
        return index;
    }

    // Sends a party at real second `now` to `floor`; returns what the dialogue printed.
    std::string send(long long now, int party, int floor)
    {
        realTime = now;
        std::optional<Sortie> sortie;
        std::string error;
        const std::string out = captured(std::to_string(floor) + "\n1\n", [&] {
            sortie = launchSortie(party, postings.barracks().at(party), roster, state, rng, realClock);
        }, error);
        check(error.empty() && sortie.has_value(), "launchSortie does not send them: " + error);
        if (sortie)
            state.sorties.push_back(*sortie);
        return out;
    }

    // catchUp at real second `now`.
    void look(long long now)
    {
        realTime = now;
        std::string error;
        printed += captured("", [&] {
            catchUp(postings, roster, state, encounters, injuries, rng, realClock);
        }, error);
        check(error.empty(), "catchUp throws: " + error);
    }

    int health(int id) const
    {
        return roster.findUnitById(id).getStats().getHealth();
    }

    const Sortie *sortieOf(int party) const
    {
        for (const Sortie &s : state.sorties)
            if (s.partyIndex == party)
                return &s;
        return nullptr;
    }

    // The party's sortie played to its end on a copy, as catchUp will play it: advanceSortie changes
    // nothing but the sortie, and the party's units at home do not move while it is out.
    Sortie finished(int party) const
    {
        const Sortie *s = sortieOf(party);
        if (!s)
            throw std::logic_error("finished: party " + std::to_string(party) + " is not out");
        Sortie copy = *s;
        while (copy.result == StepResult::Ongoing)
            advanceSortie(copy, postings.barracks().at(party), roster, state, encounters, injuries);
        return copy;
    }

    std::string saveText(const std::string &name) const
    {
        saveGame(DIR + name, state, roster, postings.barracks(), postings.camp());
        return readAll(DIR + name);
    }

    // Loads `text` in place of this world's state, roster and postings, as quitting and coming back
    // would; the encounters, the injuries and the rng at home stay as they were.
    void loadText(const std::string &name, const std::string &text)
    {
        std::ofstream(DIR + name, std::ios::binary | std::ios::trunc) << text;
        GameState loaded;
        Roster roster2;
        Barracks barracks;
        TrainingCamp camp;
        std::string error;
        try
        {
            check(loadGame(DIR + name, loaded, roster2, barracks, camp), "load: the save is not there");
        }
        catch (const std::exception &e)
        {
            check(false, "load: " + name + " refuses: " + e.what());
            return;
        }
        state = loaded;
        roster = roster2;
        std::vector<Postings::Moved> moved2;
        postings = Postings::fromSave(barracks, camp, state, moved2);
    }

    void reload(const std::string &name)
    {
        loadText(name, saveText(name));
    }
};

static int climberHealth(const Sortie &s)
{
    return s.climbers.empty() ? -1 : s.climbers[0].getStats().getHealth();
}

static long long capped(long long health, long long more, long long maxHealth = 100)
{
    return std::min(maxHealth, health + more);
}

static void foreign()
{
    World w;
    w.unit(1, "Anselm", 100);
    w.unit(3, "Hazel", 40);
    const int p1 = w.party("Party 1", {1});
    w.send(1000, p1, 1);
    const long long r = returnAt(w.finished(p1));
    w.look(1000 + r);
    check(w.sortieOf(p1) == nullptr, "foreign: Party 1 is not back at returnAt");
    check(w.health(3) == capped(40, gain(0, r)),
          "foreign: Hazel is at " + str(w.health(3)) + " when Party 1 is back at " + str(r) + ", not "
              + str(capped(40, gain(0, r))));
}

// Anselm alone in Party 1, at 40/100, sent at game second 0.
static World loneParty()
{
    World w;
    w.unit(1, "Anselm", 40);
    w.party("Party 1", {1});
    w.send(1000, 0, 1);
    return w;
}

static void alone()
{
    World w = loneParty();
    const Sortie f = w.finished(0);
    const long long r = returnAt(f);
    const int h = climberHealth(f);
    for (long long t = 37 * MIN; t < r + 10 * HOUR; t += 37 * MIN)
    {
        w.look(1000 + t);
        if (t < r && w.health(1) != 40)
        {
            check(false, "alone: Anselm mends at home while he is in the tower");
            break;
        }
    }
    w.look(1000 + r + 10 * HOUR);
    check(w.health(1) == capped(h, gain(r, r + 10 * HOUR)),
          "alone: ten hours after coming down at " + str(h) + ", Anselm is at " + str(w.health(1)) + ", not "
              + str(capped(h, gain(r, r + 10 * HOUR))));
}

static void late()
{
    World w = loneParty();
    const Sortie f = w.finished(0);
    const long long r = returnAt(f);
    const int h = climberHealth(f);
    w.look(1000 + r + 5 * HOUR);
    check(w.health(1) == capped(h, gain(r, r + 5 * HOUR)),
          "late: looked at five hours after coming down at " + str(h) + ", Anselm is at " + str(w.health(1))
              + ", not " + str(capped(h, gain(r, r + 5 * HOUR))));
}

static void two()
{
    World w;
    w.unit(1, "Anselm", 40);
    w.unit(2, "Brannoc", 30);
    w.unit(3, "Hazel", 20);
    const int p1 = w.party("Party 1", {1});
    const int p2 = w.party("Party 2", {2});
    w.send(1000, p1, 1);
    w.send(1000, p2, 2);
    const Sortie f1 = w.finished(p1), f2 = w.finished(p2);
    const long long r1 = returnAt(f1), r2 = returnAt(f2);
    check(r1 != r2, "two: both back at the same second, so the case proves nothing");
    const long long t = std::max(r1, r2) + HOUR;
    w.look(1000 + t);
    check(w.state.sorties.empty(), "two: somebody is still out");
    check(w.health(1) == capped(climberHealth(f1), gain(r1, t)),
          "two: Anselm is at " + str(w.health(1)) + ", not " + str(capped(climberHealth(f1), gain(r1, t))));
    check(w.health(2) == capped(climberHealth(f2), gain(r2, t)),
          "two: Brannoc is at " + str(w.health(2)) + ", not " + str(capped(climberHealth(f2), gain(r2, t))));
    check(w.health(3) == capped(20, gain(0, t)),
          "two: Hazel is at " + str(w.health(3)) + ", not " + str(capped(20, gain(0, t))));
}

static void tower()
{
    World w(12);
    w.unit(1, "Anselm", 40);
    w.unit(2, "Brannoc", 100);
    w.unit(3, "Hazel", 20);
    const int p1 = w.party("Party 1", {1});
    const int p2 = w.party("Party 2", {2});
    w.send(1000, p1, 1);
    w.send(1000, p2, 2);
    const Sortie f1 = w.finished(p1);
    const long long r1 = returnAt(f1), r2 = returnAt(w.finished(p2));
    check(r2 < r1, "tower: Party 2 is not back while Party 1 is still out, so the case proves nothing");
    bool homeMoved = false, copyMended = false;
    int lastCopy = -1;
    for (long long t = MIN; t < r1; t += MIN)
    {
        w.look(1000 + t);
        homeMoved = homeMoved || w.health(1) != 40;
        const Sortie *s = w.sortieOf(p1);
        if (s && !s->climbers.empty())
        {
            copyMended = copyMended || (lastCopy >= 0 && climberHealth(*s) > lastCopy);
            lastCopy = climberHealth(*s);
        }
    }
    check(w.sortieOf(p2) == nullptr, "tower: Party 2 did not come back");
    check(!homeMoved, "tower: Anselm's health at home moved while he was in the tower");
    check(!copyMended, "tower: the party's copy up there mended");
    w.look(1000 + r1 + HOUR);
    check(w.health(1) == capped(climberHealth(f1), gain(r1, r1 + HOUR)),
          "tower: an hour after coming down at " + str(climberHealth(f1)) + ", Anselm is at " + str(w.health(1))
              + ", not " + str(capped(climberHealth(f1), gain(r1, r1 + HOUR))));
}

static void ceiling()
{
    World w;
    w.unit(3, "Hazel", 95);
    Unit &hazel = w.roster.findUnitById(3);
    hazel.setStats(Stats(95, 100, 12, 13));
    hazel.addInjury(Injury{"One-Handed", 3, 0});
    w.unit(4, "Ilse", 100);
    w.look(1000 + 10 * HOUR);
    const Unit &h = w.roster.findUnitById(3);
    check(h.getStats().getHealth() == 100, "ceiling: Hazel is at " + str(h.getStats().getHealth()) + ", not 100");
    check(h.getStats().getMaxHealth() == 100 && h.getStats().getStrength() == 12 && h.getStats().getConstitution() == 13,
          "ceiling: rest moved the maximum, STR or CON");
    check(h.getInjuries().size() == 1, "ceiling: rest touched the permanent injuries");
    check(w.health(4) == 100, "ceiling: Ilse, whole, is not at 100");
}

static void printed()
{
    World w;
    w.unit(1, "Anselm", 40);
    w.unit(3, "Hazel", 20);
    const int p1 = w.party("Party 1", {1});
    w.look(1000 + HOUR);
    check(w.health(1) == 45, "printed: Anselm is not at 45 an hour in: " + str(w.health(1)));
    w.reload("printed1.txt");
    const std::string dialogue = w.send(1000 + 3 * HOUR, p1, 1);
    check(dialogue.find("HP 45/100") != std::string::npos,
          "printed: the dialogue two hours on does not show Anselm at 45/100");
    w.reload("printed2.txt");
    w.look(1000 + 3 * HOUR + 45 * MIN);      // entered at 3:30, no round yet
    const Sortie *s = w.sortieOf(p1);
    check(s && s->played == 1 && climberHealth(*s) == 45,
          "printed: Anselm went up with " + str(s ? climberHealth(*s) : -1) + ", not the 45 the dialogue showed");
    check(w.health(1) == 45, "printed: Anselm at home is not as he left");
    check(w.health(3) == capped(20, gain(0, 3 * HOUR + 45 * MIN)),
          "printed: Hazel is at " + str(w.health(3)) + ", not " + str(capped(20, gain(0, 3 * HOUR + 45 * MIN)))
              + ": home did not rest on from the last look, across the save");
}

static void rng()
{
    World w;
    w.unit(3, "Hazel", 40);
    const std::mt19937 before = w.rng;
    w.look(1000 + 5 * HOUR);
    check(w.health(3) == 65, "rng: Hazel is not at 65 five hours in: " + str(w.health(3)));
    check(w.rng == before, "rng: a call that only rests moved home's rng");
}

static void scale()
{
    World w(3, 10);
    w.unit(3, "Hazel", 40);
    w.look(1000 + HOUR);
    check(w.health(3) == capped(40, gain(0, 10 * HOUR)),
          "scale: an hour at scale 10 leaves Hazel at " + str(w.health(3)) + ", not "
              + str(capped(40, gain(0, 10 * HOUR))));
}

static void back()
{
    World w;
    w.unit(3, "Hazel", 40);
    w.look(1000 + 2 * HOUR);
    check(w.health(3) == 50, "back: Hazel is not at 50 two hours in: " + str(w.health(3)));
    w.look(1000 + HOUR);
    check(w.health(3) == 50, "back: the clock wound back moved Hazel to " + str(w.health(3)));
    w.look(1000 + 2 * HOUR + 30 * MIN);
    check(w.health(3) == capped(40, gain(0, 2 * HOUR + 30 * MIN)),
          "back: half an hour after the clock came back, Hazel is at " + str(w.health(3)) + ", not "
              + str(capped(40, gain(0, 2 * HOUR + 30 * MIN))));
}

static void grid()
{
    World w;
    w.unit(3, "Hazel", 40);
    w.look(1000 + 719);
    check(w.health(3) == 40, "grid: an HP mended at 11:59");
    w.look(1000 + 720);
    check(w.health(3) == 41, "grid: no HP mended at 12:00");

    World g;
    g.unit(3, "Hazel", 40);
    g.look(1000 + 1000);
    check(g.health(3) == 41, "grid: not one HP at 1000 seconds");
    g.look(1000 + 1439);
    check(g.health(3) == 41, "grid: the second HP comes before 24:00");
    g.look(1000 + 1440);
    check(g.health(3) == 42, "grid: the second HP is not at 24:00 when the game looked at 1000 seconds: "
                                 + str(g.health(3)));
}

static void additive()
{
    int differ = 0;
    for (unsigned int pattern = 1; pattern <= 100; ++pattern)
    {
        World w;
        w.unit(3, "Hazel", 1, 1000);
        std::mt19937 when(pattern);
        std::uniform_int_distribution<int> step(1, 1500);
        long long t = 0;
        for (int call = 0; call < 50; ++call)
        {
            t += step(when);
            w.look(1000 + t);
        }
        if (w.health(3) != capped(1, gain(0, t), 1000))
            ++differ;
    }
    check(differ == 0, "additive: " + str(differ) + " of 100 patterns of looks do not give what one look gives");
}

static void mends()
{
    World w;
    w.unit(3, "Hazel", 40);
    w.look(1000 + 1000);                             // rest counted to 1000, Hazel at 41
    const long long at = (1000 / P + (100 - 41)) * P;
    const long long given = mendsAtIfAny(w.roster.findUnitById(3), 1000, 0);
    check(given == at, "mends: mendsAt gives " + str(given) + ", not " + str(at)
                           + (given == -1 ? " (there is no mendsAt)" : ""));
    w.look(1000 + at - 1);
    check(w.health(3) == 99, "mends: a second before mendsAt Hazel is at " + str(w.health(3)) + ", not 99");
    w.look(1000 + at);
    check(w.health(3) == 100, "mends: at mendsAt Hazel is at " + str(w.health(3)) + ", not whole");
    check(mendsAtIfAny(w.roster.findUnitById(3), at, 0) <= at, "mends: a whole unit mends after now");
}

// A save written now, as a build from before rest was kept would have written it: version 4, without
// the rested line.
static std::string asVersion4(std::string text)
{
    const size_t v = text.find("version 5\n");
    if (v == 0)
        text.replace(0, 10, "version 4\n");
    const size_t rested = text.find("\nrested ");
    if (rested != std::string::npos)
        text.erase(rested, text.find('\n', rested + 1) - rested);
    return text;
}

static void migrate()
{
    // QA's case: Party 1 on a Hold of 12 rounds since 0, the last look at 5:00 (rounds up to 5:00 played,
    // the next at 5:30), Party 2 sent at 5:10 and saved there. Rest was counted to 5:00; the nearest
    // event pending is 5:30 and the clock 5:10, so it counts from 5:10 -- ten minutes lost, none given.
    World w(12);
    w.unit(1, "Anselm", 100);
    w.unit(2, "Brannoc", 100);
    w.unit(3, "Hazel", 40);
    w.party("Party 1", {1});
    w.party("Party 2", {2});
    w.send(1000, 0, 1);
    w.look(1000 + 5 * HOUR);
    check(w.health(3) == 65, "migrate: Hazel is not at 65 at 5:00: " + str(w.health(3)));
    w.send(1000 + 5 * HOUR + 10 * MIN, 1, 2);
    w.loadText("migrate1.txt", asVersion4(w.saveText("migrate1.txt")));
    w.look(1000 + 5 * HOUR + 10 * MIN);
    check(w.health(3) == 65, "migrate: loaded at 5:10, Hazel is at " + str(w.health(3))
                                 + ", not 65: rest given from before the last look");
    w.look(1000 + 6 * HOUR);
    check(w.health(3) == capped(65, gain(5 * HOUR + 10 * MIN, 6 * HOUR)),
          "migrate: at 6:00 Hazel is at " + str(w.health(3)) + ", not "
              + str(capped(65, gain(5 * HOUR + 10 * MIN, 6 * HOUR))));

    // Party 1's floor over at 2:00 and the look at 2:10, back at 2:30 (nobody hurt), and Party 2 sent at
    // 2:40 and saved there: the nearest event is the return, 2:30, before the clock. Rest counted from
    // the clock would have passed the return, and the return could not rest up to it.
    World o;
    o.unit(1, "Anselm", 100);
    o.unit(2, "Brannoc", 100);
    o.unit(3, "Hazel", 40);
    o.party("Party 1", {1});
    o.party("Party 2", {2});
    o.send(1000, 0, 1);
    o.look(1000 + 2 * HOUR + 10 * MIN);
    const Sortie *s = o.sortieOf(0);
    check(s && s->result != StepResult::Ongoing && returnAt(*s) == 2 * HOUR + 30 * MIN,
          "migrate: Party 1 is not over at 2:10 and due back at 2:30, so the case proves nothing");
    check(o.health(3) == 50, "migrate: Hazel is not at 50 at 2:10: " + str(o.health(3)));
    o.send(1000 + 2 * HOUR + 40 * MIN, 1, 2);
    o.loadText("migrate2.txt", asVersion4(o.saveText("migrate2.txt")));
    o.look(1000 + 2 * HOUR + 40 * MIN);
    check(o.sortieOf(0) == nullptr, "migrate: Party 1 is not back once loaded at 2:40");
    check(o.health(3) == capped(50, gain(2 * HOUR + 30 * MIN, 2 * HOUR + 40 * MIN)),
          "migrate: loaded at 2:40, Hazel is at " + str(o.health(3)) + ", not "
              + str(capped(50, gain(2 * HOUR + 30 * MIN, 2 * HOUR + 40 * MIN))));
}

// Edric a trainee under Dagny, and Party 1 (Anselm, unhurt) back from floor 1 at 2:30. Edric starts so
// that rest would take him past his maximum before the return, and the camp's tick on that return
// knocks him: what he is left with depends on rest stopping at the return, the knock, and rest going on.
static World campWorld(unsigned int seed, int edric = 95)
{
    World w;
    w.rng.seed(seed);
    w.unit(1, "Anselm", 100);
    w.unit(4, "Dagny", 100);
    w.unit(5, "Edric", edric);
    w.party("Party 1", {1});
    w.postings.addTrainer(4, w.roster);
    w.postings.assignTrainee(4, 5, w.roster);
    w.send(1000, 0, 1);
    return w;
}

static void knock()
{
    // The first seed whose tick knocks Edric for 11 or more (a scrape is 10 to 25), so that the cap
    // decides something on every side of it.
    unsigned int seed = 0;
    long long r = 0;
    int knocked = -1;
    for (unsigned int s = 1; s <= 3000 && seed == 0; ++s)
    {
        World w = campWorld(s);
        r = returnAt(w.finished(0));
        w.look(1000 + r);
        if (w.printed.find("Edric takes a hard knock") != std::string::npos && w.health(5) <= 89)
        {
            seed = s;
            knocked = w.health(5);
        }
    }
    check(seed != 0, "knock: no seed up to 3000 has the camp knock Edric below 90 on the return");
    if (seed == 0)
        return;
    // Rest draws nothing, so the same seed knocks for the same; and rest up to the return takes Edric
    // from 95 to his maximum before the knock, so he is left as one who was whole all along.
    World whole = campWorld(seed, 100);
    whole.look(1000 + r);
    check(knocked == whole.health(5), "knock: Edric is at " + str(knocked) + " after the knock, and one whole from the "
                                          "start at " + str(whole.health(5)) + ": rest did not reach the maximum before it");
    World later = campWorld(seed);
    later.look(1000 + r + 2 * HOUR);
    check(later.health(5) == capped(knocked, gain(r, r + 2 * HOUR)),
          "knock: looked at two hours after the return, Edric is at " + str(later.health(5)) + ", not "
              + str(capped(knocked, gain(r, r + 2 * HOUR))) + " (seed " + str(seed) + ")");
}

int main()
{
    std::filesystem::create_directories(DIR);
    try
    {
        std::cout << "1. foreign" << std::endl;
        foreign();
        std::cout << "2. alone" << std::endl;
        alone();
        std::cout << "3. late" << std::endl;
        late();
        std::cout << "4. two" << std::endl;
        two();
        std::cout << "5. tower" << std::endl;
        tower();
        std::cout << "6. ceiling" << std::endl;
        ceiling();
        std::cout << "7. printed" << std::endl;
        printed();
        std::cout << "8. rng" << std::endl;
        rng();
        std::cout << "9. scale" << std::endl;
        scale();
        std::cout << "10. back" << std::endl;
        back();
        std::cout << "11. grid" << std::endl;
        grid();
        std::cout << "12. additive" << std::endl;
        additive();
        std::cout << "13. mends" << std::endl;
        mends();
        std::cout << "14. migrate" << std::endl;
        migrate();
        std::cout << "15. knock" << std::endl;
        knock();
    }
    catch (const std::exception &e)
    {
        check(false, std::string("threw where it should not: ") + e.what());
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL (" + std::to_string(failures) + ")") << std::endl;
    return failures == 0 ? 0 : 1;
}
