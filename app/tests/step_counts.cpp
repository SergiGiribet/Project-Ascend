// How many steps a floor takes, and what being late says (6c-3b). A measurement more than a test: it
// plays a grid of floors -- every mission, difficulties from a walkover to hopeless, parties of one to
// four from the Generator, many seeds -- with advanceSortie alone, nothing printed and nothing brought
// home, and reports:
//
//   - per mission, the steps each floor took (the calls after entering): mean, median, 90th
//     percentile and most, next to what estimateMinutes counts for it. That is what the table in
//     estimateMinutes is calibrated against: Hold and Rescue their rounds, Slay 3, Retrieve 2, and an
//     unknown floor 4;
//   - with rule A of the wipe (returnAt), how often a party that is late -- back after its estimate,
//     strictly -- is a party that is gone: P(dead | late), with the floor known (the estimate from its
//     own objective) and unknown (the estimate for a floor nobody has seen), and how often the living
//     are late too. Rule A tells a wipe at the estimate plus 30 at the earliest, so every wipe is late;
//     what keeps late from meaning dead is the living who are late as well.
//
//   - rest against the sortie (6c-4, "recovery slower than a sortie"): for each party that went up
//     whole and came back with someone wounded, the time until the worst of them is whole again --
//     mendsAt, the game's own, from the moment they are back -- over the time the sortie took. The
//     guard is on the parity band (92 to 108 %), where floors are closest: the median has to be 2 or
//     more. At 12 minutes an HP it was 2.24 on QA's grid in the debate; below about 11 it falls under.
//
// What it checks, and exits 1 on: every floor ends (no sortie plays more than MAX_CALLS calls); every
// wipe is late, with either estimate; the grid reaches wipes and late survivors at all; and rest at
// parity takes, at the median, at least twice what the sortie took. It never writes a file. Run from a
// directory with resources/ in it, like the other tests.
#include "Incursion.h"
#include "Generator.h"

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <map>

static const int MAX_CALLS = 200;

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

struct Tally
{
    std::vector<int> steps;
    std::vector<int> overTable;   // steps minus what estimateMinutes counts for the floor
};

struct Lateness
{
    int deadLate = 0, deadOnTime = 0, aliveLate = 0, aliveOnTime = 0;

    void add(bool dead, bool late)
    {
        if (dead)
            ++(late ? deadLate : deadOnTime);
        else
            ++(late ? aliveLate : aliveOnTime);
    }

    void print(const std::string &name) const
    {
        const int late = deadLate + aliveLate;
        const int alive = aliveLate + aliveOnTime;
        std::cout << std::fixed << std::setprecision(2) << "  " << name << ": P(dead | late) = "
                  << (late ? static_cast<double>(deadLate) / late : 0.0) << " (" << deadLate << " of " << late
                  << "), P(late | alive) = " << (alive ? static_cast<double>(aliveLate) / alive : 0.0) << " ("
                  << aliveLate << " of " << alive << "), wipes on time: " << deadOnTime << std::endl;
    }
};

static int percentile(std::vector<int> v, int p)
{
    std::sort(v.begin(), v.end());
    return v.empty() ? 0 : v[std::min(v.size() - 1, v.size() * static_cast<size_t>(p) / 100)];
}

static double percentile(std::vector<double> v, int p)
{
    std::sort(v.begin(), v.end());
    return v.empty() ? 0 : v[std::min(v.size() - 1, v.size() * static_cast<size_t>(p) / 100)];
}

static double median(std::vector<double> v)
{
    std::sort(v.begin(), v.end());
    if (v.empty())
        return 0;
    const size_t n = v.size();
    return n % 2 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2;
}

int main()
{
    const std::vector<Encounter> encounters = loadEncounters("resources/encounters.txt");
    const std::vector<Injury> injuries = loadInjuries("resources/injuries.txt");

    const ObjectiveType types[] = {ObjectiveType::Slay, ObjectiveType::Hold, ObjectiveType::Retrieve,
                                   ObjectiveType::Rescue};
    // Difficulty as a percentage of what the party rolls before luck (power + fit), as in
    // equivalence.cpp: dense around parity, where floors are long and close.
    const int percents[] = {60, 85, 92, 97, 100, 103, 108, 115, 140};
    const int SEEDS = 40;

    std::map<ObjectiveType, Tally> tallies;
    Lateness known, unknown;
    std::vector<double> restOverSortie;   // at parity, parties that went up whole and came back wounded
    int failures = 0, cases = 0;
    for (ObjectiveType type : types)
        for (int percent : percents)
            for (int seed = 1; seed <= SEEDS; ++seed)
            {
                Roster roster;
                GameState state;
                Barracks barracks;
                std::mt19937 genRng(static_cast<unsigned int>(seed * 7919 + percent));
                Generator gen("resources", genRng);
                barracks.create("A");
                const int partySize = 1 + seed % 4;
                for (int i = 0; i < partySize; ++i)
                {
                    int id = state.nextUnitId++;
                    roster.addUnit(gen.generateUnit(id, state.necropolis, SUMMON_TIERS[seed % 3]));
                    if (seed % 4 == 1) // already hurt, so that floors also break parties
                    {
                        Unit &u = roster.findUnitById(id);
                        u.takeDamage(u.getStats().getMaxHealth() * 3 / 4);
                    }
                    barracks.assign(id, 0, roster);
                }

                int expected = 0;
                for (int id : barracks.at(0).getMembersIds())
                {
                    const Unit &u = roster.findUnitById(id);
                    expected += u.getStats().getStrength() + u.getStats().getConstitution()
                                + traitFit(type, u.getSkills());
                }
                const int difficulty = std::max(10, expected * percent / 100);
                const int floors[] = {2, 6, 14};
                const int floor = floors[(seed / 3) % 3];
                const bool counted = type == ObjectiveType::Hold || type == ObjectiveType::Rescue;
                const Objective objective{type, difficulty, counted ? 3 + seed % 3 : 0};
                state.floorObjectives[floor] = objective;

                Sortie sortie;
                sortie.number = ++state.incursionCount;
                sortie.partyIndex = 0;
                sortie.floor = floor;
                sortie.seed = static_cast<unsigned int>(seed * 104729 + difficulty * 31 + static_cast<int>(type));
                while (sortie.result == StepResult::Ongoing && sortie.played < MAX_CALLS)
                    advanceSortie(sortie, barracks.at(0), roster, state, encounters, injuries);
                ++cases;
                if (sortie.result == StepResult::Ongoing)
                {
                    std::cout << "  FAIL: a " << typeName(type) << " floor did not end in " << MAX_CALLS << " calls"
                              << std::endl;
                    ++failures;
                    continue;
                }

                const int steps = sortie.played - 1;
                Tally &tally = tallies[type];
                tally.steps.push_back(steps);
                tally.overTable.push_back(steps - (estimateMinutes(objective) - 2 * MARCH_MINUTES) / STEP_MINUTES);

                const bool dead = sortie.climbers.empty();
                // Rest against the sortie: the worst wounded of a party that went up whole, from the
                // moment they are back (rest is counted to returnAt as they come home).
                if (!dead && seed % 4 != 1 && percent >= 92 && percent <= 108)
                {
                    const long long back = returnAt(sortie);
                    long long whole = back;
                    for (const Unit &u : sortie.climbers)
                        whole = std::max(whole, mendsAt(u, back));
                    if (whole > back)
                        restOverSortie.push_back(static_cast<double>(whole - back) / (back - sortie.leftAt));
                }
                for (const bool isKnown : {true, false})
                {
                    sortie.estimate = isKnown ? estimateMinutes(objective) : estimateMinutes(std::nullopt);
                    const bool late = returnAt(sortie) - sortie.leftAt > 60LL * sortie.estimate;
                    (isKnown ? known : unknown).add(dead, late);
                    if (dead && !late)
                    {
                        std::cout << "  FAIL: a wipe on a " << typeName(type) << " floor is not late with the "
                                  << (isKnown ? "known" : "unknown") << " estimate" << std::endl;
                        ++failures;
                    }
                }
            }

    std::cout << cases << " floors played" << std::endl;
    std::cout << "Steps per floor (calls after entering), and against the estimate's table:" << std::endl;
    for (ObjectiveType type : types)
    {
        const Tally &t = tallies[type];
        double mean = 0;
        for (int s : t.steps)
            mean += s;
        mean = t.steps.empty() ? 0 : mean / t.steps.size();
        int over = 0;
        for (int d : t.overTable)
            over += d > 0;
        std::cout << std::fixed << std::setprecision(2) << "  " << std::left << std::setw(9) << typeName(type)
                  << std::right << " mean " << mean << ", median " << percentile(t.steps, 50) << ", p90 "
                  << percentile(t.steps, 90) << ", most " << percentile(t.steps, 100) << "; over the table in "
                  << over << " of " << t.steps.size() << std::endl;
    }
    std::cout << "Rule A of the wipe:" << std::endl;
    known.print("floor known  ");
    unknown.print("floor unknown");

    const double restMedian = median(restOverSortie);
    std::cout << std::fixed << std::setprecision(2) << "Rest at parity, the worst wounded whole again over the sortie: median "
              << restMedian << " (p10 " << percentile(restOverSortie, 10) << ", p90 " << percentile(restOverSortie, 90)
              << ") over " << restOverSortie.size() << " parties, at " << REST_MINUTES_PER_HP << " minutes an HP"
              << std::endl;
    if (restOverSortie.empty() || restMedian < 2.0)
    {
        std::cout << "  FAIL: at parity, rest does not take at least twice the sortie at the median" << std::endl;
        ++failures;
    }

    if (known.deadLate == 0 || known.aliveLate == 0 || unknown.aliveLate == 0)
    {
        std::cout << "  FAIL: the grid does not reach wipes and late survivors" << std::endl;
        ++failures;
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL (" + std::to_string(failures) + ")") << std::endl;
    return failures == 0 ? 0 : 1;
}
