// Mid-floor save test (6c-2b, and the chronicle of 2d-6). NOT part of the game build (tasks.json
// compiles main.cpp and src/*.cpp only); it builds its own worlds in memory and writes its saves
// next to itself, never to app/save.txt. From the repo root, with build/ (ignored by git) as the
// scratch directory:
//
//   mkdir -p build/save_midfloor && cp -r app/resources build/save_midfloor/
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/save_midfloor.cpp app/src/*.cpp -o build/save_midfloor/save_midfloor
//   (cd build/save_midfloor && ./save_midfloor)
//
// Exit 0 and "PASS" is the pass.
//
// The rule: closing the game in the middle of a floor must change nothing. A sortie stopped after
// any number of advanceSortie calls, written with saveGame, read back with loadGame into a fresh
// world and played on to the end must print the same chronicle, character for character, and
// leave the same world behind as the same sortie played without stopping. "The same world" is
// compared as the text of a final saveGame from each side, which is everything the game keeps.
//
// Three kinds of split, told apart in the report:
//   - control: stopped before the party enters (no floor state yet). This already worked before
//     6c-2b; if it fails, the save loses something other than the floor, and the floor cases
//     cannot be trusted until that is fixed.
//   - mid-floor: stopped after entering, with the floor still Ongoing. This is what 6c-2b adds:
//     until the floor state and the rng are saved, the reloaded party walks onto the floor again.
//   - floor over: stopped after the last step and before returnSortie. Everything the floor did is
//     in the save and must come back; HOW it ended is not, so here the test itself carries
//     Cleared or Lost across the reload. A loaded game could not tell them apart today, and
//     would play one step too many. The game never saves there yet; once it can, the save has to
//     keep the outcome and this split has to read it from there.
//
// What the saves went through is counted too, and the test fails if any count is 0: mid-floor with
// somebody already dead up there, with a permanent injury taken on this floor, with extra essence
// found on a Retrieve and not paid yet; with the floor over, taken with nobody left; and, at any
// split, with a unit carrying two or more permanent injuries. They are read from the chronicle and
// from the save's text, not from where the game keeps them, so the counts mean the same whether the
// steps play on the roster or on the sortie's own copy of the party.
//
// Home does not move while the party is up there: every save made after the party entered, with
// the floor going or over, says exactly what the save made before it entered says about everything
// but the sortie -- the roster, every unit's wounds and experience, the graves, the essence, the
// parties. Whatever happens up there reaches home in returnSortie and not before.
//
// And the chronicle's own rules, checked on the same runs:
//   - no advanceSortie call writes to std::cout, neither the ones that return Ongoing nor the one
//     that ends the floor: nobody is watching until returnSortie brings the party back;
//   - every advanceSortie call adds to the end of the chronicle and changes nothing before it;
//   - the tower record does not move before returnSortie;
//   - the chronicle comes back from the save byte for byte, and a sortie with none writes no key;
//   - with two sorties out at once, each gets its own chronicle back (a small world of its own).
//
// The grid follows equivalence.cpp (the same world builder, plus two injuries: see buildWorld),
// smaller: every mission, three difficulties around parity plus the LAST_LEGS row, SEEDS seeds, and
// every split point of every sortie.
#include "Incursion.h"
#include "Generator.h"
#include "SaveGame.h"
#include "Utils.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>

static const char *typeName(ObjectiveType t)
{
    switch (t)
    {
    case ObjectiveType::Slay:     return "Slay";
    case ObjectiveType::Hold:     return "Hold";
    case ObjectiveType::Retrieve: return "Retrieve";
    case ObjectiveType::Rescue:   return "Rescue";
    }
    return "?";
}

// The difficulty of a row apart, as in equivalence.cpp: a floor far too easy for one unit on 1 HP,
// so any incident on the way out kills them and the floor is taken with nobody left.
static const int LAST_LEGS = 40;

struct Case
{
    ObjectiveType type;
    int percent;
    int seed;
};

// One world, built the same way every time for the same case: a party of 1-4 generated units,
// sometimes hurt, sometimes greedy, on one floor with its objective set, and the sortie already
// in state.sorties -- where saveGame looks for it. The first unit on the roster stays at home and
// the rest join the party from the last to the first, so neither who is in it nor their order can
// be read off the roster.
//
// One thing equivalence.cpp does not do: the first unit in the party sets out with two permanent
// injuries already, two different ones, so every save holds a unit whose injuries have a "which"
// and an "in what order". Without it, a save with two injuries on one unit needed a lucky draw of
// the rng, and a change in the builder made the only one there was go away. They are only
// recorded (addInjury), not applied (applyInjury): no stat changes and no rng draw, so every
// sortie plays exactly as it would without them.
static void buildWorld(const Case &c, const std::vector<Injury> &injuries,
                       GameState &state, Roster &roster, Barracks &barracks)
{
    std::mt19937 genRng(static_cast<unsigned int>(c.seed * 7919 + c.percent));
    Generator gen("resources", genRng);
    state.lastSeen = 1; // a version 3 save says when the game last looked (QA, #23): long ago
    barracks.create("A");
    const bool lastLegs = c.percent == LAST_LEGS;
    const int partySize = lastLegs ? 1 : 1 + c.seed % 4;
    for (int i = 0; i <= partySize; ++i)
    {
        int id = state.nextUnitId++;
        roster.addUnit(gen.generateUnit(id, state.necropolis, SUMMON_TIERS[c.seed % 3]));
        Unit &u = roster.findUnitById(id);
        if (lastLegs)
            u.takeDamage(u.getStats().getMaxHealth() - 1);
        else if (c.seed % 4 == 1)
            u.takeDamage(u.getStats().getMaxHealth() * 3 / 4);
        if (c.seed % 5 == 0)
        {
            u.addSkill("Greedy");
            u.addSkill("Curious");
        }
    }
    for (int i = partySize; i > 0; --i)
        barracks.assign(roster.units().at(i).getId(), 0, roster);
    Unit &scarred = roster.findUnitById(barracks.at(0).getMembersIds().front());
    const size_t bank = injuries.size();
    scarred.addInjury(injuries.at(static_cast<size_t>(c.seed) % bank));
    scarred.addInjury(injuries.at(static_cast<size_t>(c.seed + 5) % bank));

    int expected = 0;
    for (int id : barracks.at(0).getMembersIds())
    {
        const Unit &u = roster.findUnitById(id);
        expected += u.getStats().getStrength() + u.getStats().getConstitution()
                    + traitFit(c.type, u.getSkills());
    }
    const int difficulty = std::max(10, expected * c.percent / 100);
    const int floors[] = {2, 6, 14};
    const int floor = floors[(c.seed / 3) % 3];
    const int rounds = 3 + c.seed % 3;
    const bool counted = c.type == ObjectiveType::Hold || c.type == ObjectiveType::Rescue;
    state.floorObjectives[floor] = Objective{c.type, difficulty, counted ? rounds : 0};

    Sortie sortie;
    sortie.number = ++state.incursionCount; // as launchSortie does; without one, loading would give it one
    sortie.partyIndex = 0;
    sortie.floor = floor;
    sortie.leftAt = 0;
    sortie.estimate = estimateMinutes(std::nullopt); // as launchSortie does for a floor nobody has seen
    sortie.seed = static_cast<unsigned int>(c.seed * 104729 + difficulty * 31 + static_cast<int>(c.type));
    state.sorties.push_back(sortie);
}

static std::string readFile(const std::string &path)
{
    std::ifstream in(path);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

// What the console showed and the final world of one run. `calls` counts every advanceSortie made,
// the entering one included, so a run with calls == N had N - 1 places it could have been stopped.
struct Run
{
    std::string printed;
    std::string finalSave;
    int calls = 0;
    int loudOngoing = 0; // advanceSortie calls that returned Ongoing and wrote to std::cout
    int loudLast = 0;    // the same for the call that ended the floor
    int chronicleLost = 0; // calls that did not add to the chronicle, or changed what it said
    bool earlyRecord = false;     // highestFloor moved before returnSortie
    bool chronicleSaved = true;   // false if the save changed the chronicle or wrote it wrong

    // What the world held at the moment it was saved. All false if it never was.
    bool savedDead = false;       // somebody had fallen up there
    bool savedInjury = false;     // somebody had taken a permanent injury up there
    bool savedTwoInjuries = false; // the save holds a unit with two or more, so which and in what order matter
    bool savedExtra = false;      // a Retrieve with essence found beyond the objective
    bool savedTakenByNobody = false; // the floor over and taken, and nobody left up there
    bool homeMoved = false;       // a save after entering says something else about home than before
};

// What a save says about home: everything before the first sortie, which saveGame writes last.
static std::string homePart(const std::string &save)
{
    return save.substr(0, save.find("\n[sortie]\n"));
}

static bool has(const std::string &text, const std::string &what)
{
    return text.find(what) != std::string::npos;
}

// Whether the save holds a unit with two or more permanent injuries: two injury lines in a row
// belong to the same unit, wherever it is kept.
static bool twoInjuriesInARow(const std::string &save)
{
    for (size_t at = save.find("\ninjury "); at != std::string::npos; at = save.find("\ninjury ", at + 1))
    {
        const size_t next = save.find('\n', at + 1);
        if (next != std::string::npos && save.compare(next, 8, "\ninjury ") == 0)
            return true;
    }
    return false;
}

// Plays the case to the end. If stopAfter >= 0, after that many calls the world is saved, thrown
// away, and loaded into a fresh one that plays on; stopAfter == 0 saves before the party enters.
// If those calls ended the floor, only returnSortie is left, and `result` -- kept here, not in the
// save -- tells it how the floor ended.
// Either way the party comes back through returnSortie, and only then is the final world saved.
static Run play(const Case &c, int stopAfter,
                const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries)
{
    Run run;
    std::streambuf *old = std::cout.rdbuf();
    std::ostringstream sink;
    std::cout.rdbuf(sink.rdbuf());

    GameState state;
    Roster roster;
    Barracks barracks;
    buildWorld(c, injuries, state, roster, barracks);
    std::vector<Postings::Moved> moved;
    Postings postings = Postings::fromSave(std::move(barracks), TrainingCamp(), state, moved);
    saveGame("home.txt", state, roster, postings.barracks(), postings.camp());
    const std::string homeBefore = homePart(readFile("home.txt"));

    const int recordBefore = state.highestFloor;
    StepResult result = StepResult::Ongoing;
    for (;;)
    {
        if (run.calls == stopAfter)
        {
            const std::string &told = state.sorties.at(0).chronicle;
            run.savedDead = has(told, " falls on floor ");
            run.savedInjury = has(told, " carries the tower's mark for good -- ")
                              || has(told, " will never be whole again -- ");
            if (const std::optional<FloorState> &fs = state.sorties.at(0).fs)
                if (const RetrieveState *rs = std::get_if<RetrieveState>(&fs->mission))
                    run.savedExtra = rs->extra > 0;
            run.savedTakenByNobody = result == StepResult::Cleared && has(told, "The tower claims them all.");

            saveGame("midfloor.txt", state, roster, postings.barracks(), postings.camp());
            const std::string saved = readFile("midfloor.txt");
            run.savedTwoInjuries = twoInjuriesInARow(saved);
            if (stopAfter > 0 && homePart(saved) != homeBefore)
                run.homeMoved = true;

            GameState loadedState;
            Roster loadedRoster;
            Barracks loadedBarracks;
            TrainingCamp loadedCamp;
            loadGame("midfloor.txt", loadedState, loadedRoster, loadedBarracks, loadedCamp);

            const std::string &chronicle = state.sorties.at(0).chronicle;
            const std::string &file = saved;
            run.chronicleSaved = loadedState.sorties.at(0).chronicle == chronicle
                && (file.find("\nchronicle") != std::string::npos) == !chronicle.empty()
                && file.find("\nchronicle \n") == std::string::npos; // a blank line is the bare key

            std::vector<Postings::Moved> loadedMoved;
            Postings loadedPostings = Postings::fromSave(std::move(loadedBarracks), std::move(loadedCamp),
                                                         loadedState, loadedMoved);
            state = std::move(loadedState);
            roster = std::move(loadedRoster);
            postings = std::move(loadedPostings);
        }
        if (result != StepResult::Ongoing)
            break;
        // A cap well above any real floor, so a save that loses the step count cannot hang the test.
        if (run.calls > 500)
        {
            sink << "\n!!! more than 500 calls, the floor never ended\n";
            break;
        }
        const size_t before = sink.str().size();
        const std::string told = state.sorties.at(0).chronicle;
        result = advanceSortie(state.sorties.at(0), postings.party(0), roster, state, encounters, injuries);
        ++run.calls;
        if (sink.str().size() != before)
            ++(result == StepResult::Ongoing ? run.loudOngoing : run.loudLast);
        const std::string &now = state.sorties.at(0).chronicle;
        if (now.size() <= told.size() || now.compare(0, told.size(), told) != 0)
            ++run.chronicleLost;
    }

    run.earlyRecord = state.highestFloor != recordBefore;
    returnSortie(state.sorties.at(0), result == StepResult::Cleared, postings.party(0), roster, state);

    saveGame("final.txt", state, roster, postings.barracks(), postings.camp());
    run.finalSave = readFile("final.txt");

    std::cout.rdbuf(old);
    run.printed = sink.str();
    return run;
}

// The first line where two texts part, for the report.
static std::string firstDifference(const std::string &a, const std::string &b)
{
    std::istringstream sa(a), sb(b);
    std::string la, lb;
    int n = 1;
    for (;; ++n)
    {
        bool ha = static_cast<bool>(std::getline(sa, la));
        bool hb = static_cast<bool>(std::getline(sb, lb));
        if (!ha && !hb)
            return "(no line differs)";
        if (!ha) la = "<end>";
        if (!hb) lb = "<end>";
        if (!ha || !hb || la != lb)
            return "line " + std::to_string(n) + "\n      uninterrupted: " + la + "\n      reloaded:      " + lb;
    }
}

// Two parties in the tower at once, each stopped after 0, 1 or 2 calls -- so every mix of an empty
// chronicle and one with text, in both orders -- saved together and loaded back. Returns how many of
// the 9 saves gave a sortie anything but its own chronicle. Both floors are long Holds with strong
// parties, so none of them can be over in two calls.
static int mixedUpChronicles(const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries)
{
    int broken = 0;
    for (int callsA = 0; callsA <= 2; ++callsA)
        for (int callsB = 0; callsB <= 2; ++callsB)
        {
            GameState state;
            state.lastSeen = 1; // a version 3 save says when the game last looked (QA, #23)
            Roster roster;
            Barracks barracks;
            const int calls[] = {callsA, callsB};
            for (int i = 0; i < 2; ++i)
            {
                Unit unit(i + 1);
                unit.setName(i == 0 ? "Anselm" : "Berta");
                unit.setStats(Stats(100, 100, 50, 50));
                roster.addUnit(unit);
                barracks.assign(i + 1, barracks.create(i == 0 ? "A" : "B"), roster);

                Sortie sortie;
                sortie.partyIndex = i;
                sortie.floor = 2 + i; // different floors, so the two headings always differ
                sortie.seed = static_cast<unsigned int>(100 + i);
                sortie.estimate = estimateMinutes(std::nullopt);
                state.floorObjectives[sortie.floor] = Objective{ObjectiveType::Hold, 60, 5};
                state.sorties.push_back(sortie);
            }
            for (int i = 0; i < 2; ++i)
                for (int n = 0; n < calls[i]; ++n)
                    advanceSortie(state.sorties.at(i), barracks.at(i), roster, state, encounters, injuries);

            saveGame("two.txt", state, roster, barracks, TrainingCamp());
            GameState loadedState;
            Roster loadedRoster;
            Barracks loadedBarracks;
            TrainingCamp loadedCamp;
            loadGame("two.txt", loadedState, loadedRoster, loadedBarracks, loadedCamp);

            bool ok = loadedState.sorties.size() == 2;
            for (int i = 0; ok && i < 2; ++i)
                ok = loadedState.sorties.at(i).chronicle == state.sorties.at(i).chronicle
                    && state.sorties.at(i).chronicle.empty() == (calls[i] == 0);
            if (!ok)
                ++broken;
        }
    return broken;
}

int main()
{
    const std::vector<Encounter> encounters = loadEncounters("resources/encounters.txt");
    const std::vector<Injury> injuries = loadInjuries("resources/injuries.txt");

    const ObjectiveType types[] = {ObjectiveType::Slay, ObjectiveType::Hold,
                                   ObjectiveType::Retrieve, ObjectiveType::Rescue};
    const int percents[] = {LAST_LEGS, 85, 100, 115};
    const int SEEDS = 10;

    int controls = 0, controlsBroken = 0;
    int splits = 0, splitsBroken = 0;
    int overs = 0, oversBroken = 0;
    int savedDead = 0, savedInjury = 0, savedExtra = 0, savedTakenByNobody = 0, savedTwoInjuries = 0;
    int calls = 0, endings = 0, loudOngoing = 0, loudLast = 0;
    int earlyRecords = 0, chroniclesBroken = 0, chroniclesLost = 0, homesMoved = 0;
    bool reported = false;

    for (ObjectiveType type : types)
        for (int percent : percents)
            for (int seed = 1; seed <= SEEDS; ++seed)
            {
                const Case c{type, percent, seed};
                const Run whole = play(c, -1, encounters, injuries);
                calls += whole.calls;
                ++endings;
                loudOngoing += whole.loudOngoing;
                loudLast += whole.loudLast;
                chroniclesLost += whole.chronicleLost;
                if (whole.earlyRecord) ++earlyRecords;

                // 0 is the control; 1 .. calls-1 stop with the party on the floor and the floor
                // still going; calls stops with the floor over and only returnSortie left.
                for (int stop = 0; stop <= whole.calls; ++stop)
                {
                    const Run split = play(c, stop, encounters, injuries);
                    const bool sameText = split.printed == whole.printed;
                    if (!split.chronicleSaved) ++chroniclesBroken;
                    if (split.homeMoved) ++homesMoved;
                    if (split.savedTwoInjuries) ++savedTwoInjuries;
                    const bool sameWorld = split.finalSave == whole.finalSave;
                    const bool ok = sameText && sameWorld;

                    if (stop == 0)
                    {
                        ++controls;
                        if (!ok) ++controlsBroken;
                    }
                    else if (stop < whole.calls)
                    {
                        ++splits;
                        if (!ok) ++splitsBroken;
                        if (split.savedDead) ++savedDead;
                        if (split.savedInjury) ++savedInjury;
                        if (split.savedExtra) ++savedExtra;
                    }
                    else
                    {
                        ++overs;
                        if (!ok) ++oversBroken;
                        if (split.savedTakenByNobody) ++savedTakenByNobody;
                    }

                    if (!ok && !reported)
                    {
                        std::cout << "first broken case: " << typeName(type) << " " << percent << "% seed " << seed
                                  << ", stopped after " << stop << " of " << whole.calls << " calls"
                                  << (stop == 0 ? " (control)" : stop == whole.calls ? " (floor over)" : "")
                                  << std::endl;
                        if (!sameText)
                            std::cout << "  printed text differs at " << firstDifference(whole.printed, split.printed)
                                      << std::endl;
                        if (!sameWorld)
                            std::cout << "  final world differs at " << firstDifference(whole.finalSave, split.finalSave)
                                      << std::endl;
                        reported = true;
                    }
                }
            }

    std::cout << "controls (saved before entering): " << controls - controlsBroken << " of " << controls
              << " match" << std::endl;
    std::cout << "mid-floor (saved with the floor going): " << splits - splitsBroken << " of " << splits
              << " match" << std::endl;
    std::cout << "floor over (saved before the party is back): " << overs - oversBroken << " of " << overs
              << " match" << std::endl;
    std::cout << "mid-floor saves with somebody dead: " << savedDead << ", with a new permanent injury: "
              << savedInjury << ", with extra essence: " << savedExtra << std::endl;
    std::cout << "floor-over saves taken with nobody left: " << savedTakenByNobody << std::endl;
    std::cout << "saves with a unit carrying 2+ injuries: " << savedTwoInjuries << " of "
              << controls + splits + overs << std::endl;

    std::cout << "advanceSortie calls that print: " << loudOngoing << " of " << calls - endings
              << " Ongoing, " << loudLast << " of " << endings << " that end the floor" << std::endl;
    std::cout << "calls that lost or changed the chronicle: " << chroniclesLost << " of " << calls << std::endl;
    std::cout << "records raised before the party is back: " << earlyRecords << " of " << endings << std::endl;
    std::cout << "chronicles the save changed: " << chroniclesBroken << " of " << controls + splits + overs << std::endl;
    std::cout << "saves after entering where home had moved: " << homesMoved << " of " << splits + overs << std::endl;
    const int mixedUp = mixedUpChronicles(encounters, injuries);
    std::cout << "saves that mixed up two chronicles: " << mixedUp << " of 9" << std::endl;

    if (loudOngoing > 0 || loudLast > 0)
    {
        std::cout << "FAIL: a step printed; nobody is watching a console until the party is back" << std::endl;
        return 1;
    }
    if (chroniclesLost > 0)
    {
        std::cout << "FAIL: a step did not add to the end of the chronicle" << std::endl;
        return 1;
    }
    if (homesMoved > 0)
    {
        std::cout << "FAIL: home learned of something before the party was back" << std::endl;
        return 1;
    }
    if (earlyRecords > 0)
    {
        std::cout << "FAIL: the record knew the floor was taken before the party was back" << std::endl;
        return 1;
    }
    if (chroniclesBroken > 0 || mixedUp > 0)
    {
        std::cout << "FAIL: the chronicle does not survive the save" << std::endl;
        return 1;
    }
    if (controlsBroken > 0)
    {
        std::cout << "FAIL: the save loses something besides the floor; fix that before trusting the rest"
                  << std::endl;
        return 1;
    }
    if (splits == 0)
    {
        std::cout << "FAIL: no sortie was ever stopped mid-floor, the case is not exercised" << std::endl;
        return 1;
    }
    if (savedDead == 0 || savedInjury == 0 || savedExtra == 0 || savedTakenByNobody == 0
        || savedTwoInjuries == 0)
    {
        std::cout << "FAIL: no save went through one of the cases counted above, so it proves nothing about it"
                  << std::endl;
        return 1;
    }
    if (splitsBroken > 0 || oversBroken > 0)
    {
        std::cout << "FAIL" << std::endl;
        return 1;
    }
    std::cout << "PASS" << std::endl;
    return 0;
}
