// What home shows of a party in the tower. NOT part of the game build (tasks.json compiles main.cpp and
// src/*.cpp only); it builds its own worlds in memory and never reads or writes app/save.txt. From the
// repo root, with build/ (ignored by git) as the scratch directory:
//
//   mkdir -p build/home_text && cp -r app/resources build/home_text/
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/home_text.cpp app/src/*.cpp -o build/home_text/home_text
//   (cd build/home_text && ./home_text)
//
// Exit 0 and "PASS" is the pass. It also writes home_text_screens.txt next to itself: the home screens
// at the first step where somebody has fallen and the floor is still going, colour codes left out.
//
// The rule (decided 2026-12-16): home does not know what has happened up there until the party is
// back. So, for as long as a sortie is out:
//   - in the lists (the roster, the parties) each of its members is one line with no figures,
//     "[3] Beatrice (2*) [Party 1, in the tower]"; on the roster, the injuries it left with follow in
//     red, as for anyone (Girquell, 2026-12-18: a missing hand stays missing), and none taken up there;
//   - the unit's sheet is the unit as it left, under "In the tower. This is how they left.";
//   - a hook is on the sheet and in no list of parties, for anyone, at home or up there (Girquell,
//     2026-12-18) -- the party that comes back down included -- and inspectUnits, behind both View the
//     roster and View the parties, shows the same sheet;
//   - one who has fallen up there looks exactly like one who is still alive;
//   - printSorties says nothing of what has happened up there.
// The test plays real sorties step by step (advanceSortie) and, after every step until returnSortie,
// prints every home screen that shows a unit or a sortie. Each must be byte for byte what it was when
// the party had been sent and had not yet entered, and must have the shape above. It counts the units
// in the tower with an injury from before they left, and the steps with somebody fallen, with a copy
// up there that no longer matches home, with an injury taken up there and with essence waiting, the
// members with a hook checked and the returns with a survivor who has one; any of them at 0 means the
// case was not reached, and it fails.
//
// The printers take who is in the tower only from step 5 on. The shims below call them the new way
// when that compiles and the old way when it does not, so the same file builds against the sources
// from before (4f159ec) and fails there on the text, not on the build. The int and the long make the
// first overload the better match when it compiles.
#include "Incursion.h"
#include "Utils.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>

static int failures = 0;
static int awayWithOldInjury = 0; // units in the tower, checked, with an injury from before they left
static int membersWithHook = 0;    // party members with a hook, checked: not in the list, on the sheet

static void check(bool ok, const std::string &what)
{
    if (!ok)
    {
        std::cout << "  FAIL: " << what << std::endl;
        ++failures;
    }
}

template <typename F>
static std::string captured(F fn)
{
    std::streambuf *old = std::cout.rdbuf();
    std::ostringstream sink;
    std::cout.rdbuf(sink.rdbuf());
    fn();
    std::cout.rdbuf(old);
    return sink.str();
}

// The shims -------------------------------------------------------------------------------------------
template <typename R>
static auto listRoster(const R &roster, const Barracks &b, const std::vector<int> &away, int)
    -> decltype(roster.printRoster(b.memberTags(), {}, {}, away), void())
{
    roster.printRoster(b.memberTags(), {}, {}, away);
}

template <typename R>
static void listRoster(const R &roster, const Barracks &b, const std::vector<int> &, long)
{
    roster.printRoster(b.memberTags(), {}, {});
}

template <typename B>
static auto listParties(const B &barracks, const Roster &roster, const std::vector<int> &away, int)
    -> decltype(barracks.printAll(roster, away), void())
{
    barracks.printAll(roster, away);
}

template <typename B>
static void listParties(const B &barracks, const Roster &roster, const std::vector<int> &, long)
{
    barracks.printAll(roster);
}

template <typename U>
static auto sheet(const U &unit, bool inTower, int) -> decltype(unit.printUnit(inTower), void())
{
    unit.printUnit(inTower);
}

template <typename U>
static void sheet(const U &unit, bool, long)
{
    unit.printUnit();
}

// inspectUnits came with the hooks (2026-12-18); before it, there is nothing to call.
template <typename R>
static auto inspect(const R &roster, const GameState &state, const Barracks &barracks, int)
    -> decltype(inspectUnits(roster, state, barracks), void())
{
    inspectUnits(roster, state, barracks);
}

template <typename R>
static void inspect(const R &, const GameState &, const Barracks &, long)
{
}

// The world -------------------------------------------------------------------------------------------
static Unit makeUnit(int id, const std::string &name, int race, int hp, int strength)
{
    Unit unit(id);
    unit.setName(name);
    unit.setRace(race);
    unit.setStats(Stats(hp, 100, strength, strength));
    return unit;
}

// Home and Bea stay at home, Home in the Bench; Party 1 climbs. Two of the four climbers are on their
// last legs, so somebody falls with the floor still going. Ciro carries a hook and two injuries; Home
// carries a hook too, so the parties are checked for hooks at home as well as up there.
struct World
{
    GameState state;
    Roster roster;
    Barracks barracks;

    explicit World(unsigned seed)
    {
        const int bench = barracks.create("Bench");
        const int party = barracks.create("Party 1");
        Unit home = makeUnit(1, "Home", 1, 100, 10);
        home.setHook("They swore never to climb, and keep the oath");
        roster.addUnit(home);
        Unit ciro = makeUnit(4, "Ciro", 3, 100, 30);
        ciro.setHook("They dream of Odile, and wake up counting steps");
        ciro.addInjury(Injury{"One-Handed", 3, 0});
        ciro.addInjury(Injury{"Broken Ribs", 2, 3});
        const std::vector<Unit> climbers = {makeUnit(2, "Aldo", 2, 20, 30), makeUnit(3, "Beatrice", 2, 20, 30),
                                            ciro, makeUnit(5, "Dina", 4, 100, 30)};
        for (const Unit &u : climbers)
        {
            roster.addUnit(u);
            barracks.assign(u.getId(), party, roster);
        }
        roster.addUnit(makeUnit(6, "Bea", 1, 60, 12));
        barracks.assign(1, bench, roster);
        state.floorObjectives[3] = Objective{ObjectiveType::Hold, 260, 5};
        state.essence = 12;
        state.incursionCount = 6;
        Sortie sortie;
        sortie.number = ++state.incursionCount;
        sortie.partyIndex = party;
        sortie.floor = 3;
        sortie.leftAt = 0; // a year before the game clock: printSorties says they are late
        state.clock = 365LL * 24 * 60 * 60;
        sortie.seed = seed;
        state.sorties.push_back(sortie);
    }

    Sortie &sortie() { return state.sorties.at(0); }
    Team &party() { return barracks.at(1); }
};

// Every home screen that shows a unit or a sortie, as main.cpp calls it (the camp is left out: a unit in
// the camp is never in a party, so never in the tower).
static std::string homeScreens(const World &w)
{
    const std::vector<int> away = awayUnitIds(w.state, w.barracks);
    return captured([&] {
        std::cout << "== sorties" << std::endl;
        printSorties(w.state, w.barracks);
        std::cout << "== essence " << w.state.essence << ", record " << w.state.highestFloor << ", on the roster "
                  << w.roster.size() << std::endl;
        std::cout << "== roster" << std::endl;
        listRoster(w.roster, w.barracks, away, 0);
        std::cout << "== parties" << std::endl;
        listParties(w.barracks, w.roster, away, 0);
        for (const Unit &u : w.roster.units())
        {
            std::cout << "== sheet " << u.getId() << std::endl;
            sheet(u, unitIsAway(w.state, w.barracks, u.getId()), 0);
        }
        std::cout << "== necropolis" << std::endl;
        w.state.necropolis.print();
    });
}

static std::vector<std::string> linesOf(const std::string &text)
{
    std::vector<std::string> lines;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line))
        lines.push_back(line);
    return lines;
}

static std::string withoutColour(const std::string &text)
{
    std::string out;
    for (size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] == '\x1b')
        {
            while (i < text.size() && text[i] != 'm')
                ++i;
            continue;
        }
        out += text[i];
    }
    return out;
}

// The block of the screens that starts at "== <name>" and ends before the next "== ".
static std::vector<std::string> section(const std::string &screens, const std::string &name)
{
    std::vector<std::string> out;
    bool in = false;
    for (const std::string &line : linesOf(screens))
    {
        if (line.rfind("== ", 0) == 0)
        {
            in = line == "== " + name;
            continue;
        }
        if (in)
            out.push_back(line);
    }
    return out;
}

static bool has(const std::vector<std::string> &lines, const std::string &line)
{
    return std::find(lines.begin(), lines.end(), line) != lines.end();
}

// The shape the rule asks for, checked on one set of screens.
static void checkShape(const World &w, const std::string &screens, const std::string &when)
{
    const std::vector<std::string> roster = section(screens, "roster");
    const std::vector<std::string> parties = section(screens, "parties");
    // The waiting list: the sortie's number, the party and the floor they went up to, nothing more.
    check(has(section(screens, "sorties"), "  Sortie 7: Party 1 went up to floor 3. They should have been back by now."),
          when + ": the waiting list does not read \"Sortie 7: Party 1 went up to floor 3. They should have been"
                 " back by now.\"");
    for (int id : w.barracks.at(1).getMembersIds())
    {
        const Unit &u = w.roster.findUnitById(id);
        const std::string line = "  [" + std::to_string(id) + "] " + u.getName() + " (" + std::to_string(u.getRace())
                                 + "*) [Party 1, in the tower]";
        // On the roster, the injuries it left with follow, in red, as for a unit at home.
        std::string injured;
        for (const Injury &injury : u.getInjuries())
            injured += (injured.empty() ? "" : ", ") + injuryLabel(injury);
        if (!injured.empty())
            ++awayWithOldInjury;
        const std::string rosterLine = COLOR_CYAN + line + COLOR_RESET
                                       + (injured.empty() ? "" : std::string(" ") + COLOR_RED + "{" + injured + "}"
                                                                     + COLOR_RESET);
        check(has(roster, rosterLine), when + ": the roster has no \"" + withoutColour(rosterLine) + "\"");
        check(has(parties, line), when + ": the parties have no \"" + line + "\"");

        // The sheet: the unit as it left, with the line that says so after its name, and its health with
        // no colour, which at home it has when wounded (6c-4).
        const std::vector<std::string> card = section(screens, "sheet " + std::to_string(id));
        std::vector<std::string> atHome = linesOf(captured([&] { sheet(u, false, 0); }));
        for (std::string &cardLine : atHome)
            if (withoutColour(cardLine).rfind("  HP ", 0) == 0)
                cardLine = withoutColour(cardLine);
        atHome.insert(atHome.begin() + std::min<size_t>(2, atHome.size()), "  In the tower. This is how they left.");
        check(card == atHome, when + ": the sheet of " + u.getName() + " is not the unit as it left under the line");
    }
    for (const std::string &line : roster)
        if (line.find("in the tower") != std::string::npos)
            check(line.find(" - ") == std::string::npos,
                  when + ": a roster line of a unit in the tower carries figures: " + withoutColour(line));
    for (const std::string &line : parties)
        if (line.find("in the tower") != std::string::npos)
            check(line.find(" - ") == std::string::npos, when + ": a party line of a unit in the tower carries figures: "
                                                             + line);
    // A hook is on the sheet and in no list of parties, at home (Home) or up there (Ciro). Only a unit
    // that has one is checked and counted: an empty hook is in every line, and would prove nothing.
    for (const int id : {1, 4})
    {
        const std::string &hook = w.roster.findUnitById(id).getHook();
        if (hook.empty())
            continue;
        ++membersWithHook;
        check(screens.find("== parties\n") != std::string::npos
                  && std::none_of(parties.begin(), parties.end(),
                                  [&](const std::string &line) { return line.find(hook) != std::string::npos; }),
              when + ": the hook of unit " + std::to_string(id) + " is in the list of parties");
        check(has(section(screens, "sheet " + std::to_string(id)), "  Hook:   " + hook),
              when + ": the hook of unit " + std::to_string(id) + " is not on its sheet");
    }
    // Those at home keep their figures, their tag and a sheet with no word of the tower.
    for (const int id : {1, 6})
        check(!has(section(screens, "sheet " + std::to_string(id)), "  In the tower. This is how they left."),
              when + ": the sheet of unit " + std::to_string(id) + ", at home, says they are in the tower");
    check(has(roster, COLOR_CYAN + std::string("  [1] Home (1*) - Lv 1 - HP 100/100 - XP 0 [Bench]") + COLOR_RESET),
          when + ": Home's roster line changed");
    check(has(roster, "  [6] Bea (1*) - Lv 1 - " + std::string(COLOR_YELLOW) + "HP 60/100" + COLOR_RESET + " - XP 0"), when + ": Bea's roster line changed");
    check(has(parties, "  [1] Home (1*) - Lv 1 - HP 100/100 - XP 0"), when + ": Home's party line changed");
}

// The injuries the copy up there has that its unit at home did not leave with.
static std::vector<Injury> newInjuries(const World &w, const Unit &copy)
{
    std::vector<Injury> extra = copy.getInjuries();
    for (const Injury &old : w.roster.findUnitById(copy.getId()).getInjuries())
    {
        const std::vector<Injury>::iterator same = std::find_if(extra.begin(), extra.end(), [&](const Injury &i)
            { return i.name == old.name && i.strPenalty == old.strPenalty && i.conPenalty == old.conPenalty; });
        if (same != extra.end())
            extra.erase(same);
    }
    return extra;
}

// Figures of the copies up there that home has no business showing: a level, an XP or an HP that no unit
// at home has.
static void checkNoCopyFigures(const World &w, const std::string &screens, const std::string &when)
{
    std::set<std::string> homeFigures;
    for (const Unit &u : w.roster.units())
    {
        homeFigures.insert("Level " + std::to_string(u.getLevel()) + " ");
        homeFigures.insert("XP " + std::to_string(u.getExperience()));
        homeFigures.insert("HP " + std::to_string(u.getStats().getHealth()) + "/"
                           + std::to_string(u.getStats().getMaxHealth()));
    }
    for (const Unit &c : w.state.sorties.at(0).climbers)
    {
        const std::string figures[] = {"Level " + std::to_string(c.getLevel()) + " ",
                                       "XP " + std::to_string(c.getExperience()),
                                       "HP " + std::to_string(c.getStats().getHealth()) + "/"
                                           + std::to_string(c.getStats().getMaxHealth())};
        for (const std::string &f : figures)
            if (!homeFigures.count(f))
                check(screens.find(f) == std::string::npos,
                      when + ": \"" + f + "\", " + c.getName() + "'s figure up there, is shown at home");
    }
    // An injury taken up there: one the copy has beyond those its unit at home left with.
    std::set<std::string> homeInjuries;
    for (const Unit &u : w.roster.units())
        for (const Injury &injury : u.getInjuries())
            homeInjuries.insert(injuryLabel(injury));
    for (const Unit &c : w.state.sorties.at(0).climbers)
        for (const Injury &injury : newInjuries(w, c))
            if (!homeInjuries.count(injuryLabel(injury)))
                check(screens.find(injuryLabel(injury)) == std::string::npos,
                      when + ": \"" + injuryLabel(injury) + "\", taken up there by " + c.getName()
                          + ", is shown at home");
    const int pending = w.state.sorties.at(0).essence;
    if (pending > 0)
        check(screens.find("essence " + std::to_string(w.state.essence + pending)) == std::string::npos
                  && screens.find("essence " + std::to_string(pending) + ",") == std::string::npos,
              when + ": the essence waiting up there is shown at home");
}

// What inspectUnits prints, answered with `answers`, one per line.
static std::string inspected(const World &w, const std::string &answers)
{
    std::istringstream in(answers);
    std::streambuf *old = std::cin.rdbuf(in.rdbuf());
    const std::string out = captured([&] { inspect(w.roster, w.state, w.barracks, 0); });
    std::cin.rdbuf(old);
    return out;
}

static bool copyChanged(const World &w)
{
    for (const Unit &c : w.state.sorties.at(0).climbers)
    {
        const Unit &h = w.roster.findUnitById(c.getId());
        if (c.getLevel() != h.getLevel() || c.getExperience() != h.getExperience()
            || c.getStats().getHealth() != h.getStats().getHealth()
            || c.getStats().getMaxHealth() != h.getStats().getMaxHealth())
            return true;
    }
    return false;
}

int main()
{
    const std::vector<Encounter> encounters = loadEncounters("resources/encounters.txt");
    const std::vector<Injury> injuries = loadInjuries("resources/injuries.txt");

    const unsigned SEEDS = 200;
    int steps = 0, withFallen = 0, withAllFallen = 0, withCopyChanged = 0, withNewInjury = 0, withEssence = 0;
    int returnsWithHook = 0;
    std::string dumped;
    for (unsigned seed = 0; seed < SEEDS; ++seed)
    {
        World w(seed);
        const std::string sent = homeScreens(w);
        checkShape(w, sent, "seed " + std::to_string(seed) + ", sent");

        // Inspect: Ciro, in the tower, then Home, then nobody. Each sheet as the screens have it.
        const std::string seen = inspected(w, "4\n1\n99\n0\n");
        for (const int id : {4, 1})
        {
            const Unit &u = w.roster.findUnitById(id);
            check(seen.find(captured([&] { sheet(u, unitIsAway(w.state, w.barracks, id), 0); })) != std::string::npos
                      && seen.find("  Hook:   " + u.getHook()) != std::string::npos,
                  "seed " + std::to_string(seed) + ": inspecting unit " + std::to_string(id)
                      + " does not show its sheet, hook included");
        }
        check(seen.find("No one by that id is on the roster.") != std::string::npos,
              "seed " + std::to_string(seed) + ": inspecting an id not on the roster says nothing");
        check(seen.find("Inspect a unit? (unit id, or 0 to return)") != std::string::npos,
              "seed " + std::to_string(seed) + ": inspecting does not ask");

        StepResult result = StepResult::Ongoing;
        for (int calls = 0; result == StepResult::Ongoing && calls < 100; ++calls)
        {
            result = advanceSortie(w.sortie(), w.party(), w.roster, w.state, encounters, injuries);
            // Still up there, whatever the result, until returnSortie.
            const std::string now = homeScreens(w);
            const std::string when = "seed " + std::to_string(seed) + ", step " + std::to_string(calls + 1);
            ++steps;
            if (!w.sortie().fallen.empty())
                ++withFallen;
            if (w.sortie().climbers.empty())
                ++withAllFallen;
            if (copyChanged(w))
                ++withCopyChanged;
            if (std::any_of(w.sortie().climbers.begin(), w.sortie().climbers.end(),
                            [&](const Unit &c) { return !newInjuries(w, c).empty(); }))
                ++withNewInjury;
            if (w.sortie().essence > 0)
                ++withEssence;
            check(now == sent, when + ": home changed while the party is up there");
            checkNoCopyFigures(w, now, when);
            if (dumped.empty() && result == StepResult::Ongoing && !w.sortie().fallen.empty())
                dumped = "seed " + std::to_string(seed) + ", step " + std::to_string(calls + 1) + ", "
                         + std::to_string(w.sortie().fallen.size()) + " fallen up there\n" + withoutColour(now);
        }
        check(result != StepResult::Ongoing, "seed " + std::to_string(seed) + ": the floor never ended");

        // The party that comes back down is listed with no hooks either.
        const std::vector<Unit> back = w.sortie().climbers;
        const Sortie done = w.sortie();
        w.state.sorties.clear(); // as catchUp does before it plays the return
        const std::string told = captured([&] {
            returnSortie(done, result == StepResult::Cleared, w.party(), w.roster, w.state);
        });
        for (const Unit &u : back)
            if (!u.getHook().empty())
            {
                ++returnsWithHook;
                check(told.find(u.getHook()) == std::string::npos,
                      "seed " + std::to_string(seed) + ": " + u.getName() + "'s hook is in the party that comes back");
            }
    }
    std::ofstream("home_text_screens.txt") << dumped;

    std::cout << "  " << steps << " steps checked: " << withFallen << " with somebody fallen, " << withAllFallen
              << " with all of them, " << withCopyChanged << " with a copy that no longer matches home, "
              << withNewInjury << " with an injury taken up there, " << withEssence << " with essence waiting"
              << std::endl;
    std::cout << "  " << awayWithOldInjury << " units in the tower checked with an injury from before they left"
              << std::endl;
    std::cout << "  " << membersWithHook << " members with a hook checked, " << returnsWithHook
              << " coming back with one" << std::endl;
    check(membersWithHook > 0, "no member with a hook was checked: the case is not reached");
    check(returnsWithHook > 0, "nobody with a hook came back: the case is not reached");
    check(awayWithOldInjury > 0, "nobody in the tower had an injury from before: the case is not reached");
    check(withNewInjury > 0, "nobody took an injury up there: the case is not reached");
    check(withFallen > 0, "nobody fell up there: the case is not reached");
    check(withAllFallen > 0, "no party fell whole up there: the case is not reached");
    check(withCopyChanged > 0, "no copy up there ever differed from home: the case is not reached");
    check(withEssence > 0, "no essence ever waited up there: the case is not reached");

    if (failures > 0)
    {
        std::cout << "FAIL (" << failures << ")" << std::endl;
        return 1;
    }
    std::cout << "PASS" << std::endl;
    return 0;
}
