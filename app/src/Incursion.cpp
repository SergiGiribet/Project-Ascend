#include "Incursion.h"
#include "Utils.h"
#include "Objective.h"
#include "Scouting.h"
#include "FloorState.h"
#include "Postings.h"

#include <cstddef>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <algorithm>

struct TraitEvent
{
    std::string trait;
    int attackModifier;
    std::vector<std::string> deeds;
};

static const std::vector<TraitEvent> DAMAGE_TRAIT_EVENTS = {
    {"Brave", 8, {
                     "holds the line steady",
                     "steadies the wavering flank",
                     "meets the charge without flinching",
                     "digs in and holds fast",
                     "rallies the others with a steady shout",
                 }},
    {"Cowardly", -12, {
                          "hangs back and leaves a gap in the line",
                          "flinches at the first blow and gives ground",
                          "keeps one eye on the stairs down",
                          "lets the formation buckle",
                          "shrinks from the danger and drags the pace",
                      }},
    {"Reckless", 12, {
                         "charges headfirst into the danger",
                         "throws caution aside and presses the attack",
                         "dives into the thick of it",
                         "breaks ranks to strike the first blow",
                         "swings wild, heedless of the risk",
                     }},
};

// Round-by-round narration for Hold objectives. No trailing period: the line composes it.
static const std::vector<std::string> HOLD_HELD = {
    "the line holds",
    "they give nothing",
    "whatever comes, it breaks on them",
    "they hold, shoulder to shoulder",
    "the wall does not move",
};

static const std::vector<std::string> HOLD_GAVE_GROUND = {
    "the line buckles",
    "they are forced back a step",
    "something gets through",
    "the formation opens, and the floor finds the gap",
    "they give ground, and pay for it",
};

// The exchange with whatever holds the floor, chosen by how far the roll beat or missed the
// floor's difficulty. No trailing period: the line composes it.
static const std::vector<std::string> SLAY_CRUSHED = {
    "The blow goes in to the hilt",
    "They break something that will not mend",
    "It reels, and they do not let it recover",
    "The whole line lands at once",
    "It did not see that coming",
};

static const std::vector<std::string> SLAY_LANDED = {
    "They find the smallest opening",
    "A blow lands true",
    "It staggers",
    "The line presses in and something gives",
    "They open a wound that will not close",
};

static const std::vector<std::string> SLAY_BLOCKED = {
    "It turns the blow aside at the last moment",
    "The strike lands on nothing that matters",
    "It takes the hit on its guard and gives ground",
    "They almost had it",
    "The opening closes before they reach it",
};

static const std::vector<std::string> SLAY_MISSED = {
    "The strike never had a chance",
    "It is not where they swing",
    "They hit air, and it makes them pay",
    "The blow is nowhere near",
    "It lets them tire themselves out",
};

// Retrieve: a pass that turns nothing up. No trailing period; the line composes it.
static const std::vector<std::string> RETRIEVE_NOTHING = {
    "Nothing. Dust, and the sound of their own breathing",
    "They turn over what there is to turn over, and it is nothing",
    "Whatever this floor is keeping, it is not keeping it here",
    "Nothing yet. Somewhere above them, something shifts",
    "They work the far wall and come back with their hands empty",
};

// Retrieve: the pass that finds it.
static const std::vector<std::string> RETRIEVE_FOUND = {
    "It is under a fallen beam, and it takes three of them to lift it",
    "It had been walled in. The wall does not hold",
    "They find it where nothing should have been left",
    "It is smaller than they expected, and much heavier",
    "It comes away from the floor with a sound none of them like",
};

// Retrieve: a pass made after they already had what they came for.
static const std::vector<std::string> RETRIEVE_MORE = {
    "There is more, and they take it",
    "Another cache, tucked behind the first",
    "The floor was keeping two things. Now it keeps neither",
    "They lever up the next slab and are paid for it",
};

// Rescue: a round that closes on the captive. No trailing period; the line composes it.
static const std::vector<std::string> RESCUE_CLOSER = {
    "A door gives way ahead of them",
    "The way opens, and they take it",
    "One more corridor falls behind them",
    "They cut through and gain ground",
    "They are closer now, and something knows it",
};

// Rescue: a round that goes nowhere. The floor is not fighting them, it is delaying them.
static const std::vector<std::string> RESCUE_HELD = {
    "The floor closes ranks in front of them",
    "They lose the way and have to double back",
    "Something stands where the way was",
    "They are turned around, and it costs",
};

// Retrieve: the floor working out that they are still here. This is the warning.
static const std::vector<std::string> RETRIEVE_NOTICED = {
    "The floor has noticed them",
    "Something knows they are still here",
    "The quiet changes shape",
    "They are not alone in the room any more",
};

struct IncidentFlavor
{
    std::string cause;     // lowercase, no trailing period (necropolis composes the sentence)
    std::string woundLine; // full clause printed when the incident is not fatal
};

static const std::vector<IncidentFlavor> BOASTER_INCIDENTS = {
    {"impaled by a stray lance mid-boast", "trips over their own war story and catches a lance graze"},
    {"silenced mid-tale by a blade they never saw", "bites through their tongue mid-brag as a blade nicks past"},
    {"undone by their own legend, one line before the end", "stumbles mid-boast and takes a nasty spill"},
    {"buried under the weight of their own tall tale", "trips over their own swagger and goes down hard"},
};

static const std::vector<IncidentFlavor> NEUTRAL_INCIDENTS = {
    {"lost to a stray arrow no one saw coming", "is grazed by a stray arrow from nowhere"},
    {"claimed by a crack in the floor that wasn't there before", "stumbles into a crack that wasn't there a moment ago"},
    {"taken by an accident too strange to explain", "is caught by something too strange to explain"},
    {"crushed beneath a stone that had held for a thousand years, until now", "is clipped by a falling stone that had held for a thousand years, until now"},
};

// How far a roll can stray from what the party is worth, as a fraction of the floor's own
// difficulty. Flat luck made the game more deterministic the deeper it went -- a fixed 30 against
// a difficulty that climbs 15 a floor -- and being one-sided it meant power >= difficulty could
// never lose. A share of the floor keeps the uncertain band the same width at every depth, and
// making it symmetric puts that band around parity instead of entirely below it.
static const int LUCK_DIVISOR = 6;

static int luckSpan(int danger)
{
    return std::max(1, danger / LUCK_DIVISOR);
}
static const int BASE_INCIDENT_CHANCE = 3;
static const double DEPTH_INCREMENT = 0.3;
static const int INCIDENT_CAP = 18;
static const int FATAL_CHANCE = 18;
static const int WOUND_INJURY_CHANCE = 8;
static const int VICTIM_WEIGHT_BONUS = 2;
static const int VICTIM_WEIGHT_PENALTY = 1;
static const int SCOUT_RISK_BASE = 5;
static const int SCOUT_RISK_DIVISOR = 6;
static const int SCOUT_RISK_TRAIT = 10;
static const int SCOUT_RISK_MIN = 5;
static const int SCOUT_RISK_MAX = 60;
static const int SCOUT_WOUND_MIN = 10;
static const int SCOUT_WOUND_MAX = 25;
static const int WOUND_DMG_MIN = 15;
static const int WOUND_DMG_MAX = 40;
static const int HOLD_DMG_MIN = 10;
static const int HOLD_DMG_MAX = 25;
static const int SLAY_COUNTERS_ENDURED = 3;
static const int SLAY_CRIT_CHANCE = 8;
static const int SLAY_DMG_MIN = 15;
static const int SLAY_DMG_MAX = 40;
static const int EXPOSURE_STEP = 12;
static const int PUSH_BASE_SEARCHING = 85;
static const int PUSH_BASE_FOUND = 25;
static const int PUSH_GREEDY = 25;
static const int PUSH_CURIOUS = 15;
static const int PUSH_COWARDLY = 30;
static const int PUSH_FATIGUE = 10;
static const int EXPOSURE_CAUGHT = 100;
static const int OLD_MARCH_PER_FLOOR = 15;    // sortieMinutes only: the 6a march, per floor each way

// A party as the floor sees it: a copy of each member, in the party's order. Up there it is the
// sortie's own (Sortie::climbers), so nothing a step does reaches the roster at home.
using Party = std::vector<Unit>;

// The party as it stands at home right now, copied.
static Party partyOf(const Team &team, const Roster &roster)
{
    Party party;
    for (int id : team.getMembersIds())
        party.push_back(roster.findUnitById(id));
    return party;
}

// Where that unit stands in the party. Every caller has just taken the id from the party itself.
static size_t indexOf(const Party &party, int unitId)
{
    for (size_t i = 0; i < party.size(); ++i)
        if (party[i].getId() == unitId)
            return i;
    throw std::logic_error("No one with id " + std::to_string(unitId) + " is up there.");
}

static int teamPower(const Party &party)
{
    int power = 0;
    for (const Unit &u : party)
    {
        const Stats s = u.getStats();
        power += s.getStrength() + s.getConstitution();
    }
    return power;
}

static int teamFit(const Party &party, ObjectiveType type)
{
    int fit = 0;
    for (const Unit &u : party)
    {
        fit += traitFit(type, u.getSkills());
    }
    return fit;
}

static int floorRoll(const Party &party, ObjectiveType type, int traitMod, int danger, std::mt19937 &rng)
{
    const int span = luckSpan(danger);
    std::uniform_int_distribution<int> luck(-span, span);
    return teamPower(party) + teamFit(party, type) + traitMod + luck(rng);
}

Objective objectiveFor(int floor, GameState &state, std::mt19937 &rng)
{
    auto it = state.floorObjectives.find(floor);
    if (it == state.floorObjectives.end())
        it = state.floorObjectives.emplace(floor, makeObjective(floor, rng)).first;
    return it->second;
}

// The floor pays the party up there. Home gets the essence, and sees the experience, when they are back.
static void awardFloor(Sortie &sortie, std::ostream &out)
{
    sortie.essence += sortie.floor;
    out << "  The floor yields " << sortie.floor << " essence." << std::endl;
    for (Unit &u : sortie.climbers)
        if (u.addExperience(sortie.floor * 10) > 0)
            out << "  " << u.getName() << " reaches level " << u.getLevel() << "!" << std::endl;
}

static void printForecast(int power, int danger)
{
    const int span = luckSpan(danger);
    if (power - span >= danger)
        std::cout << COLOR_GREEN << "The way up looks clear." << COLOR_RESET << std::endl;
    else if (power >= danger)
        std::cout << COLOR_YELLOW << "The air grows heavier." << COLOR_RESET << std::endl;
    else if (power + span >= danger)
        std::cout << COLOR_RED << "Something waits above, and it is not afraid of you." << COLOR_RESET << std::endl;
    else
        std::cout << COLOR_RED << "Climbing further is death." << COLOR_RESET << std::endl;
}

static std::string describeSurvivor(int enemyHp, int enemyHpStart)
{
    if (enemyHp * 3 > enemyHpStart * 2)
        return "It is barely marked.";
    if (enemyHp * 3 > enemyHpStart)
        return "It bleeds, but it is still standing.";
    return "One more blow might have done it.";
}

static bool hasTrait(const std::vector<std::string> &traits, const std::string &trait)
{
    return std::find(traits.begin(), traits.end(), trait) != traits.end();
}

static int riskDirection(const std::vector<std::string> &skills)
{
    if (hasTrait(skills, "Reckless") || hasTrait(skills, "Boaster"))
        return 1;
    if (hasTrait(skills, "Alert"))
        return -1;
    return 0;
}

static int scoutRisk(const Unit &scout, const Objective &objective)
{
    const Stats s = scout.getStats();
    int power = s.getStrength() + s.getConstitution();
    int risk = SCOUT_RISK_BASE + (objective.difficulty - power * 2) / SCOUT_RISK_DIVISOR + SCOUT_RISK_TRAIT * riskDirection(scout.getSkills());
    return std::max(SCOUT_RISK_MIN, std::min(SCOUT_RISK_MAX, risk));
}

// Returns where the victim stands in the party, not their id.
static size_t pickWeightedVictim(const Party &party, std::mt19937 &rng)
{
    std::vector<int> weights;
    weights.reserve(party.size());
    for (const Unit &u : party)
    {
        const std::vector<std::string> &skills = u.getSkills();
        int weight = 1;
        int dir = riskDirection(skills);
        if (dir > 0)
            weight += VICTIM_WEIGHT_BONUS;
        else if (dir < 0)
            weight = std::max(1, weight - VICTIM_WEIGHT_PENALTY);
        weights.push_back(weight);
    }
    std::discrete_distribution<int> dist(weights.begin(), weights.end());
    return static_cast<size_t>(dist(rng));
}

static int incidentChance(int floor, const Party &party)
{
    int chance = BASE_INCIDENT_CHANCE + static_cast<int>(floor * DEPTH_INCREMENT);
    for (const Unit &u : party)
    {
        const std::vector<std::string> &skills = u.getSkills();
        int dir = riskDirection(skills);
        if (dir > 0)
            chance += 5;
        else if (dir < 0)
            chance -= 3;
    }
    return std::min(chance, INCIDENT_CAP);
}

static const IncidentFlavor &pickIncidentFlavor(const Unit &victim, std::mt19937 &rng)
{
    const std::vector<IncidentFlavor> &pool =
        (riskDirection(victim.getSkills()) > 0) ? BOASTER_INCIDENTS : NEUTRAL_INCIDENTS;
    std::uniform_int_distribution<size_t> dist(0, pool.size() - 1);
    return pool[dist(rng)];
}

static bool pushesOn(const Party &party, bool found, int passes, std::mt19937 &rng)
{
    int urge = found ? PUSH_BASE_FOUND : PUSH_BASE_SEARCHING;
    urge -= passes * PUSH_FATIGUE;

    for (const Unit &u : party)
    {
        const std::vector<std::string> &skills = u.getSkills();
        if (hasTrait(skills, "Greedy"))
            urge += PUSH_GREEDY;
        if (hasTrait(skills, "Curious"))
            urge += PUSH_CURIOUS;
        if (hasTrait(skills, "Cowardly"))
            urge -= PUSH_COWARDLY;
    }

    std::uniform_int_distribution<int> roll(1, 100);
    return roll(rng) <= urge;
}

// Which of a unit's traits speaks for them on this floor. Deliberately not random: a character
// who is Alert in one line and Superstitious in the next is not a character. Keyed on the id so
// two units with the same traits do not sound alike, and on the floor so the same unit is not
// stuck with one trait for their whole career -- consistent inside a scene, varied across one.
static const std::string &traitVoice(const Unit &u, int floor)
{
    const std::vector<std::string> &skills = u.getSkills();
    return skills[static_cast<size_t>(u.getId() + floor) % skills.size()];
}

// One of the party falls up there. The grave is dug now, from the copy as it is at this moment -- the
// traits it has now, not the ones it left with -- and waits in the sortie, behind the ones who fell
// before, until the party is back: at home the unit is still on the roster until then.
// Returns whether anyone is left standing.
static bool fall(Sortie &sortie, size_t index, const std::string &cause, std::ostream &out)
{
    const Unit &victim = sortie.climbers[index];
    sortie.fallen.push_back(Fallen{victim.getId(),
                                   makeDeathRecord(victim, sortie.floor, cause, sortie.number)});
    sortie.climbers.erase(sortie.climbers.begin() + static_cast<std::ptrdiff_t>(index));

    if (sortie.climbers.empty())
    {
        out << std::endl;
        out << "The tower claims them all. No one returns." << std::endl;
        return false;
    }
    return true;
}

// Hurts the member at `index` of the party up there. Returns whether anyone is left standing.
static bool hurt(size_t index, Sortie &sortie, const std::vector<Injury> &injuries,
                 const std::string &cause, int dmgMin, int dmgMax, std::mt19937 &rng, std::ostream &out)
{
    std::uniform_int_distribution<int> dmg(dmgMin, dmgMax);
    Unit &victim = sortie.climbers[index];
    victim.takeDamage(dmg(rng));

    out << "  " << victim.getName();
    if (!victim.getSkills().empty())
        out << ", " << traitVoice(victim, sortie.floor) << " as ever,";
    out << " is wounded." << std::endl; // the space belongs to the verb: a unit with no trait needs it too

    if (!victim.isAlive())
    {
        out << "  " << victim.getName();
        if (!victim.getSkills().empty())
            out << ", " << traitVoice(victim, sortie.floor) << " to the end,";
        out << " falls on floor " << sortie.floor << "." << std::endl;

        return fall(sortie, index, cause, out);
    }
    else
    {
        std::uniform_int_distribution<int> injurieRoll(1, 100);
        if (injurieRoll(rng) <= WOUND_INJURY_CHANCE)
        {
            std::string injury = applyInjury(victim, injuries, rng);
            out << "  " << victim.getName() << " carries the tower's mark for good -- "
                << injury << "." << std::endl;
        }
    }
    return true;
}

static bool woundOne(Sortie &sortie, const std::vector<Injury> &injuries, const std::string &cause,
                     int dmgMin, int dmgMax, std::mt19937 &rng, std::ostream &out)
{
    size_t victim = pickWeightedVictim(sortie.climbers, rng);
    return hurt(victim, sortie, injuries, cause, dmgMin, dmgMax, rng, out);
}

// Every member is hurt once, in the party's order as it stood when the floor was lost: the ids are
// taken first, so a death on the way does not skip the next one.
static void loseFloor(Sortie &sortie, const std::vector<Injury> &injuries, const std::string &cause,
                      int danger, std::mt19937 &rng, std::ostream &out)
{
    std::vector<int> ids;
    for (const Unit &u : sortie.climbers)
        ids.push_back(u.getId());

    for (int id : ids)
    {
        if (!hurt(indexOf(sortie.climbers, id), sortie, injuries, cause, danger / 6, danger / 3, rng, out))
            return;
    }
    out << "  They give up the floor and fall back." << std::endl;
}

void runScoutMission(int scoutId, Postings &postings, Roster &roster, GameState &state, std::mt19937 &rng)
{
    if (!roster.contains(scoutId))
    {
        std::cout << "No one by that id is on the roster." << std::endl;
        return;
    }

    int floor = state.highestFloor + 1;
    Objective objective = objectiveFor(floor, state, rng);
    Unit &scout = roster.findUnitById(scoutId);
    int risk = scoutRisk(scout, objective);

    std::cout << describeOdds(scout.getName(), risk) << std::endl;
    std::cout << "Send them up to floor " << floor << "? [1] Yes  [2] No" << std::endl;

    if (readChoice() != 1)
    {
        std::cout << "They stay where they are." << std::endl;
        return;
    }

    std::uniform_int_distribution<int> roll(1, 100);
    std::uniform_int_distribution<int> dmg(SCOUT_WOUND_MIN, SCOUT_WOUND_MAX);

    bool lost = roll(rng) <= risk;
    if (!lost)
    {
        scout.takeDamage(dmg(rng));
        lost = !scout.isAlive();
    }

    if (lost)
    {
        std::cout << scout.getName() << " goes up to floor " << floor
                  << " and does not come back." << std::endl;
        // A scout has no sortie of their own: the grave stores 0, and prints no number.
        state.necropolis.addDeath(scout, floor, "lost scouting the floor alone", 0);
        roster.removeUnitById(scoutId);
        postings.purgeDead(roster);
        return;
    }

    Report report = scoutAhead(scout, objective, rng);
    state.floorReports[floor] = report;
    std::cout << describeReport(report) << std::endl;
}

// The 6a formula, kept only for what a save from before the estimate was told.
int sortieMinutes(int floor)
{
    return 2 * OLD_MARCH_PER_FLOOR * floor + 60;
}

std::optional<Objective> knownObjective(int floor, const GameState &state)
{
    if (floor <= state.highestFloor)
    {
        auto own = state.floorObjectives.find(floor);
        if (own != state.floorObjectives.end())
            return own->second;
    }
    auto scouted = state.floorReports.find(floor);
    if (scouted != state.floorReports.end() && scouted->second.sawObjective)
        return scouted->second.claimed;
    return std::nullopt;
}

// How many steps a floor typically takes, by what is known of it: a Hold or a Rescue its rounds,
// a Slay and a Retrieve what tests/step_counts measures them to take, and an unknown floor 4. A
// Retrieve was 4 until 6c-3c: most living Retrieves came home early, and being late said far more
// about a wipe than for any other mission; with 2 it says about as much as the rest.
static const int TYPICAL_SLAY_STEPS = 3;
static const int TYPICAL_RETRIEVE_STEPS = 2;
static const int TYPICAL_UNKNOWN_STEPS = 4;

int estimateMinutes(const std::optional<Objective> &known)
{
    int steps = TYPICAL_UNKNOWN_STEPS;
    if (known)
    {
        switch (known->type)
        {
        case ObjectiveType::Hold:
        case ObjectiveType::Rescue:
            steps = known->rounds;
            break;
        case ObjectiveType::Slay:
            steps = TYPICAL_SLAY_STEPS;
            break;
        case ObjectiveType::Retrieve:
            steps = TYPICAL_RETRIEVE_STEPS;
            break;
        }
    }
    return 2 * MARCH_MINUTES + STEP_MINUTES * steps;
}

// The scale the clock runs at in this run: what turns the game minutes left into the real ones the
// player will wait.
static int scaleNow(const GameState &state)
{
    return state.scaleThisRun.value_or(state.scale);
}

// Deliberately vague, and in REAL minutes: nobody up there is checking a watch, and the player waits in
// real time whatever the scale. A part of a minute counts as a whole one, so "any time now" is never
// said with more than ten minutes to go.
static std::string waitPhrase(long long gameSecondsLeft, int scale)
{
    const long long perMinute = 60LL * scale;
    const long long minutes = (gameSecondsLeft + perMinute - 1) / perMinute;
    if (minutes <= 10)
        return "any time now";
    if (minutes <= 30)
        return "within half an hour";
    if (minutes <= 60)
        return "within the hour";
    if (minutes < 90)
        return "in about an hour";
    return "in about " + std::to_string((minutes + 30) / 60) + " hours";
}

// Below its maximum: what rest mends (6c-4). A permanent injury is not a wound: rest never touches it.
static bool isWounded(const Unit &unit)
{
    const Stats s = unit.getStats();
    return s.getHealth() < s.getMaxHealth();
}

// When a unit at home will be whole -- `wholeAt`, mendsAt's game second -- in the waiting list's words,
// counted from the clock in this run's real minutes. Rest not yet counted up to the clock can leave it
// behind; it is then "any time now", never a time gone by.
static std::string mendPhrase(long long wholeAt, const GameState &state)
{
    return waitPhrase(std::max(0LL, wholeAt - state.clock), scaleNow(state));
}

// "Beatrice", "Beatrice and Hazel", "Beatrice, Hazel and Osric".
static std::string namesOf(const std::vector<std::string> &names)
{
    std::string out;
    for (size_t i = 0; i < names.size(); ++i)
    {
        if (i > 0)
            out += i + 1 == names.size() ? " and " : ", ";
        out += names[i];
    }
    return out;
}

std::string waitLineOf(int estimate, long long leftAt, long long now, int scale)
{
    const long long due = leftAt + 60LL * estimate;
    if (now > due)
        return "They should have been back by now.";
    return "Expected back " + waitPhrase(due - now, scale) + ".";
}

// When the next call of advanceSortie is owed, in GAME seconds: entering (call 0) when the march up is
// over, and each step STEP_MINUTES after the one before it.
long long nextCallAt(const Sortie &sortie)
{
    return sortie.leftAt + 60LL * (MARCH_MINUTES + STEP_MINUTES * static_cast<long long>(sortie.played));
}

// Rule A of the wipe (Girquell, 2026-12-19), provisional until live command: the way down is slower
// with the wounded, and the news of a party that is gone takes at least half an hour past the estimate
// -- so that late does not mean alive, nor early dead.
static const int WIPE_NEWS_AFTER_ESTIMATE = 30;
static const int WIPE_NEWS_AFTER_END = 60;

long long returnAt(const Sortie &sortie)
{
    if (sortie.result == StepResult::Ongoing)
        throw std::logic_error("returnAt: sortie " + std::to_string(sortie.number) + " is not over");
    const long long lastStepEnds =
        sortie.leftAt + 60LL * (MARCH_MINUTES + STEP_MINUTES * static_cast<long long>(sortie.played - 1));
    if (!sortie.climbers.empty())
    {
        long long wounded = 0;
        for (const Unit &u : sortie.climbers)
            if (u.getStats().getHealth() < u.getStats().getMaxHealth())
                ++wounded;
        const long long size = static_cast<long long>(sortie.climbers.size() + sortie.fallen.size());
        return lastStepEnds + 60LL * MARCH_MINUTES + 60LL * MARCH_MINUTES * wounded / size;
    }
    return std::max(sortie.leftAt + 60LL * (sortie.estimate + WIPE_NEWS_AFTER_ESTIMATE),
                    lastStepEnds + 60LL * WIPE_NEWS_AFTER_END);
}

// A cleared floor still lets the tower take its cut. This used to live inside the "advances with
// ease" branch, which stopped being reachable the day all four objective types got a mechanic of
// their own -- so something we wanted was quietly dead for two days. It belongs to every clearing
// and not to one kind of it: you won, and on the way out something happened anyway.
// Always returns true: the floor WAS taken, whatever it cost afterwards.
static bool clearFloor(Sortie &sortie, const std::vector<Injury> &injuries, std::mt19937 &rng,
                       std::ostream &out)
{
    awardFloor(sortie, out);

    int chance = incidentChance(sortie.floor, sortie.climbers);
    std::uniform_int_distribution<int> incidentRoll(1, 100);
    if (sortie.climbers.empty() || incidentRoll(rng) > chance)
        return true;

    size_t index = pickWeightedVictim(sortie.climbers, rng);
    Unit &victim = sortie.climbers[index];
    const IncidentFlavor &flavor = pickIncidentFlavor(victim, rng);

    std::uniform_int_distribution<int> fatalRoll(1, 100);
    if (fatalRoll(rng) > FATAL_CHANCE)
    {
        std::uniform_int_distribution<int> dmg(WOUND_DMG_MIN, WOUND_DMG_MAX);
        victim.takeDamage(dmg(rng));
        if (victim.isAlive())
        {
            out << "  " << victim.getName() << " " << flavor.woundLine << "." << std::endl;

            std::uniform_int_distribution<int> injuryRoll(1, 100);
            if (injuryRoll(rng) <= WOUND_INJURY_CHANCE)
            {
                std::string injury = applyInjury(victim, injuries, rng);
                out << "  " << victim.getName() << " will never be whole again -- "
                    << injury << "." << std::endl;
            }
            return true;
        }
    }

    out << "  " << victim.getName() << " falls on floor " << sortie.floor << ", "
        << flavor.cause << "." << std::endl;
    fall(sortie, index, flavor.cause, out);
    return true;
}

// Opens ONE floor: rolls the encounter and the trait event, writes the briefing to `out`, and
// returns the FloorState the steps will carry from there. It only reads the party -- nothing on
// the way in can hurt anyone; that starts with the first step. These are the floor's first rolls
// and their order (encounter, coin, actor) is fixed: move one and every sortie after it plays
// differently. The scout's claim the floor is held against is the one the party left with
// (Sortie::report), not what home has heard since.
static FloorState enterFloor(int floor, const Objective &objective, const Party &party,
                             const std::optional<Report> &report, const std::vector<Encounter> &encounters,
                             std::mt19937 &rng, std::ostream &out)
{
    int fit = teamFit(party, objective.type);
    int danger = objective.difficulty;
    int traitMod = 0;

    std::uniform_int_distribution<size_t> pickEnc(0, encounters.size() - 1);
    const Encounter &enc = encounters[pickEnc(rng)];
    out << "Floor " << floor << ": " << enc.description << "." << std::endl;
    out << "Objective: " << describeObjective(objective) << std::endl;
    out << "  " << describeFit(fit) << std::endl;

    if (report && report->sawObjective && report->claimed.type != objective.type)
        out << "  " << describeMisreport(*report) << std::endl;

    std::vector<std::pair<const Unit *, const TraitEvent *>> candidates;
    for (const Unit &u : party)
    {
        for (const TraitEvent &ev : DAMAGE_TRAIT_EVENTS)
            if (hasTrait(u.getSkills(), ev.trait))
                candidates.push_back({&u, &ev});
    }

    if (!candidates.empty())
    {
        std::uniform_int_distribution<int> coin(0, 1);
        if (coin(rng) == 1)
        {
            auto selected = candidates[std::uniform_int_distribution<size_t>(0, candidates.size() - 1)(rng)];
            const TraitEvent *event = selected.second;

            const Unit &actor = *selected.first;
            out << "  " << actor.getName() << ", " << event->trait << " as ever, "
                << pickRandom(event->deeds, rng) << "." << std::endl;

            traitMod += event->attackModifier;
        }
    }

    FloorState fs;
    fs.cause = enc.cause;
    fs.traitMod = traitMod;

    // A switch with no default, so a new ObjectiveType without a state of its own is a warning
    // here instead of a floor that silently starts as a Hold.
    switch (objective.type)
    {
    case ObjectiveType::Hold:
        fs.mission = HoldState{};
        break;
    case ObjectiveType::Slay:
        fs.mission = SlayState{danger * 3 / 2, 0};
        break;
    case ObjectiveType::Retrieve:
        fs.mission = RetrieveState{};
        break;
    case ObjectiveType::Rescue:
        fs.mission = RescueState{};
        break;
    }

    return fs;
}

// Plays ONE step of a floor that enterFloor opened -- for a Hold, one round -- advancing fs and
// hurting the party as it goes. If that step is the floor's last, it also closes the floor in the
// same call (loseFloor, clearFloor, or nobody left standing; the result says which): there is
// never an empty step that only reports the end, because from 6c-3 every step costs time. fs
// must come from enterFloor for this same objective; calling again after Cleared or Lost is a
// bug. The rng draws keep the order resolveFloor made them in -- move one and every sortie after
// it changes.
static StepResult stepHold(Sortie &sortie, const Objective &objective, const std::vector<Injury> &injuries,
                           FloorState &fs, HoldState &hs, std::mt19937 &rng, std::ostream &out)
{
    int danger = objective.difficulty;

    int round = hs.round;
    int roll = floorRoll(sortie.climbers, objective.type, fs.traitMod, danger, rng);

    if (roll >= danger)
    {
        fs.lastLine = pickRandom(HOLD_HELD, rng, fs.lastLine);
        out << "  Round " << round << ": " << fs.lastLine
            << "." << std::endl;
    }
    else
    {
        fs.lastLine = pickRandom(HOLD_GAVE_GROUND, rng, fs.lastLine);
        out << "  Round " << round << ": " << fs.lastLine
            << "." << std::endl;
        ++hs.failures;
        if (!woundOne(sortie, injuries, fs.cause, HOLD_DMG_MIN, HOLD_DMG_MAX, rng, out))
        {
            return StepResult::Lost;
        }
    }

    ++hs.round;
    if (hs.round <= objective.rounds)
        return StepResult::Ongoing;

    if (hs.failures * 2 > objective.rounds)
    {
        out << "  They are pushed off the floor." << std::endl;
        loseFloor(sortie, injuries, fs.cause, danger, rng, out);
        return StepResult::Lost;
    }

    out << (hs.failures == 0 ? "  The line never broke."
                             : "  The line held, and it cost them.")
        << std::endl;
    return clearFloor(sortie, injuries, rng, out)
               ? StepResult::Cleared
               : StepResult::Lost;
}

static StepResult stepSlay(Sortie &sortie, const Objective &objective, const std::vector<Injury> &injuries,
                           FloorState &fs, SlayState &ss, std::mt19937 &rng, std::ostream &out)
{
    int danger = objective.difficulty;
    int enemyHpStart = danger * 3 / 2;

    int roll = floorRoll(sortie.climbers, objective.type, fs.traitMod, danger, rng);
    int margin = roll - danger;

    if (margin >= 0)
    {
        std::uniform_int_distribution<int> critRoll(1, 100);
        bool crit = critRoll(rng) <= SLAY_CRIT_CHANCE;

        int hit = danger / 2 + margin;
        if(crit)
            hit += enemyHpStart / 2;
        ss.enemyHp -= hit;

        const std::vector<std::string> &bank =
            (crit || margin >= luckSpan(danger)) ? SLAY_CRUSHED : SLAY_LANDED;
        fs.lastLine = pickRandom(bank, rng, fs.lastLine);
        out << "  " << fs.lastLine << "." << std::endl;
    }
    else
    {
        ++ss.failures;
        const std::vector<std::string> &bank =
            (margin >= -luckSpan(danger) / 2) ? SLAY_BLOCKED : SLAY_MISSED;
        fs.lastLine = pickRandom(bank, rng, fs.lastLine);
        out << "  " << fs.lastLine << "." << std::endl;

        if(!woundOne(sortie, injuries, fs.cause, SLAY_DMG_MIN, SLAY_DMG_MAX, rng, out))
        {
            return StepResult::Lost;
        }
    }

    if (ss.enemyHp > 0 && ss.failures < SLAY_COUNTERS_ENDURED)
        return StepResult::Ongoing;
    
    if(ss.enemyHp > 0)
    {
        out << "  " << describeSurvivor(ss.enemyHp, enemyHpStart) << std::endl;
        loseFloor(sortie, injuries, fs.cause, danger, rng, out);
        return StepResult::Lost;
    }

    out << (ss.failures == 0 ? "  It falls without landing a blow."
                             : "  It falls, and they have paid for it.")
        << std::endl;
    return clearFloor(sortie, injuries, rng, out)
                ? StepResult::Cleared
                : StepResult::Lost;
}

// Plays ONE pass of a Retrieve: the party searches, the floor notices them a little more, and then
// whoever leads decides whether to push on. Closes the floor in the same call when they are caught,
// when they stop, or when the floor takes the last of them -- and in that last case the floor is
// lost even if the thing was already found: nobody is left to carry it out.
static StepResult stepRetrieve(Sortie &sortie, const Objective &objective,
                               const std::vector<Injury> &injuries, FloorState &fs, RetrieveState &rs,
                               std::mt19937 &rng, std::ostream &out)
{
    int danger = objective.difficulty;
    std::uniform_int_distribution<int> notice(1, 100);

    rs.passes++;
    rs.exposure += EXPOSURE_STEP;

    if (floorRoll(sortie.climbers, objective.type, fs.traitMod, danger, rng) >= danger)
    {
        if (!rs.found)
        {
            rs.found = true;
            fs.lastLine = pickRandom(RETRIEVE_FOUND, rng, fs.lastLine);
            out << "  " << fs.lastLine << "." << std::endl;
        }
        else
        {
            rs.extra += sortie.floor / 2;
            fs.lastLine = pickRandom(RETRIEVE_MORE, rng, fs.lastLine);
            out << "  " << fs.lastLine << "." << std::endl;
        }
    }
    else
    {
        fs.lastLine = pickRandom(RETRIEVE_NOTHING, rng, fs.lastLine);
        out << "  " << fs.lastLine << "." << std::endl;
    }

    if (rs.exposure >= EXPOSURE_CAUGHT)
    {
        out << "  They stayed too long. What lives here comes for them." << std::endl;
        loseFloor(sortie, injuries, fs.cause, danger, rng, out);
        return StepResult::Lost;
    }

    if (notice(rng) <= rs.exposure)
    {
        fs.lastLine = pickRandom(RETRIEVE_NOTICED, rng, fs.lastLine);
        out << "  " << fs.lastLine << "." << std::endl;
        if (!hurt(pickWeightedVictim(sortie.climbers, rng), sortie, injuries, fs.cause,
                  danger / 6, danger / 3, rng, out))
            return StepResult::Lost;
    }

    if (pushesOn(sortie.climbers, rs.found, rs.passes, rng))
        return StepResult::Ongoing;

    if (!rs.found)
    {
        out << "  They give it up and go. Whatever the floor is keeping, it keeps."
            << std::endl;
        return StepResult::Lost;
    }

    if (rs.extra > 0)
    {
        sortie.essence += rs.extra;
        out << "  They come out with more than they came for: " << rs.extra
            << " essence." << std::endl;
    }
    return clearFloor(sortie, injuries, rng, out)
               ? StepResult::Cleared
               : StepResult::Lost;
}

// Plays ONE round of a Rescue: the party gains ground on the captive, or is held and someone is
// hurt. Closes the floor in the same call when they reach the captive, when the rounds run out
// (the captive's clock, fixed: they arrive in time or they do not), or when nobody is left.
static StepResult stepRescue(Sortie &sortie, const Objective &objective, const std::vector<Injury> &injuries,
                             FloorState &fs, RescueState &rs, std::mt19937 &rng, std::ostream &out)
{
    int danger = objective.difficulty;
    int reach = danger / 4; // a party at parity covers this about half the time; a weaker one does not

    int margin = floorRoll(sortie.climbers, objective.type, fs.traitMod, danger, rng) - danger;
    bool arrived = false;

    if (margin > 0)
    {
        rs.progress += margin;
        fs.lastLine = pickRandom(RESCUE_CLOSER, rng, fs.lastLine);
        out << "  " << fs.lastLine << "." << std::endl;
        arrived = rs.progress >= reach;
    }
    else
    {
        fs.lastLine = pickRandom(RESCUE_HELD, rng, fs.lastLine);
        out << "  " << fs.lastLine << "." << std::endl;
        if (!woundOne(sortie, injuries, fs.cause, HOLD_DMG_MIN, HOLD_DMG_MAX, rng, out))
        {
            return StepResult::Lost;
        }
    }

    ++rs.round;
    if (!arrived && rs.round <= objective.rounds)
        return StepResult::Ongoing;

    if (rs.progress < reach)
    {
        out << "  They are still a corridor away when the sound stops." << std::endl;
        return StepResult::Lost;
    }

    out << "  They reach the captive and cut them loose." << std::endl;
    return clearFloor(sortie, injuries, rng, out)
               ? StepResult::Cleared
               : StepResult::Lost;
}

static StepResult stepFloor(Sortie &sortie, const Objective &objective, const std::vector<Injury> &injuries,
                            FloorState &fs, std::mt19937 &rng, std::ostream &out)
{
    return std::visit(overloaded{
        [&](HoldState &hs) { return stepHold(sortie, objective, injuries, fs, hs, rng, out); },
        [&](SlayState &ss) { return stepSlay(sortie, objective, injuries, fs, ss, rng, out); },
        [&](RetrieveState &rs) { return stepRetrieve(sortie, objective, injuries, fs, rs, rng, out); },
        [&](RescueState &rs) { return stepRescue(sortie, objective, injuries, fs, rs, rng, out); },
    }, fs.mission);
}

// Opens the sortie: seeds its rng and enters the floor, with the party the sortie carries. The heading
// is not written here: returnSortie prints it, ahead of the chronicle. The objective is read with
// at(): launchSortie put it there, and the state is not ours to add to. Before, this was objectiveFor,
// which only draws when the floor has none -- so for every sortie a launch made, the rolls are the
// same ones in the same order.
// Pre: sortie.fs is empty -- the party has not entered yet -- and the sortie carries its party.
// Post: sortie.fs holds the floor as enterFloor opened it, and sortie.rng carries on from there.
//       Entering cannot hurt anyone.
static void enterSortie(Sortie &sortie, const GameState &state,
                        const std::vector<Encounter> &encounters, std::ostream &out)
{
    sortie.rng.seed(sortie.seed);
    const Objective &objective = state.floorObjectives.at(sortie.floor);
    sortie.fs = enterFloor(sortie.floor, objective, sortie.climbers, sortie.report, encounters, sortie.rng, out);
}

// Plays ONE step of a sortie already on its floor.
// Pre: enterSortie has run on this sortie, and the last step did not return Cleared or Lost.
// Post: as stepFloor. The objective is read with at(), never objectiveFor: objectiveFor may draw,
//       and a draw here would shift every roll after it.
//
// This is the seam. A step, and everything it calls, writes to `out` as it goes and never to
// std::cout: that is what lets a sortie play with nobody watching a console (2d-6). advanceSortie
// passes a stream that ends up in sortie.chronicle, and returnSortie is the one that prints it.
static StepResult stepSortie(Sortie &sortie, const GameState &state,
                             const std::vector<Injury> &injuries, std::ostream &out)
{
    const Objective &objective = state.floorObjectives.at(sortie.floor);
    return stepFloor(sortie, objective, injuries, sortie.fs.value(), sortie.rng, out);
}

StepResult advanceSortie(Sortie &sortie, const Team &team, const Roster &roster, const GameState &state,
                         const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries)
{
    if (sortie.result != StepResult::Ongoing)
        throw std::logic_error("advanceSortie: sortie " + std::to_string(sortie.number) + " is already over");

    // The copy is taken once, as they go in, and from then on the floor only ever sees the copy.
    std::ostringstream out;
    StepResult result = StepResult::Ongoing;
    if (!sortie.fs)
    {
        sortie.climbers = partyOf(team, roster);
        enterSortie(sortie, state, encounters, out);
    }
    else
        result = stepSortie(sortie, state, injuries, out);
    sortie.chronicle += out.str();
    ++sortie.played;
    sortie.result = result;
    return result;
}

// Everything the sortie brings home lands first, all of it and once, and only then is it told, in the
// order decided on 2026-12-16: a heading that gives nothing away; the chronicle; one line per fallen,
// in the order they fell, so the player finds each name in the story before the reward; the result,
// with the record and the essence -- and, if the floor paid them and nobody came back, "What the floor
// paid them stays up there, with them."; and those who came back, or, if nobody did, "No one came back
// to tell it. The tower remembers.". Nothing is printed, saved or asked in
// between, so there is no moment when home knows half.
// What lands: the essence, if anybody came back to carry it; the graves, in the order they fell, each taking its unit off the roster;
// the survivors as they came down -- wounds, injuries, traits, experience and level -- over the
// units that stayed on the roster as they left; the party purged of its dead; and the record.
// On `cleared`: a floor cleared and then paid for on the way out (clearFloor's residual incident,
// even if it takes the last of them) is still taken -- what happened afterwards is a separate
// thing. Dying before the floor is done is not that: a Retrieve wiped after the find is lost, not
// taken.
// The rule loadGame holds a save to (checkCarriedParty), held here to the sortie about to land: every
// member of the party is in it exactly once, as a climber or as a fallen, and nobody else is. Checked
// before anything lands, so a sortie that breaks it leaves home exactly as it was. The same error type
// as the loader's and disbandParty's: a contract broken by what the caller handed in.
static void checkCarriesItsParty(const Sortie &sortie, const Team &team)
{
    const std::string where = " in sortie " + std::to_string(sortie.number);
    const std::vector<int> &members = team.getMembersIds();
    auto times = [&sortie](int id) {
        return std::count_if(sortie.climbers.begin(), sortie.climbers.end(),
                             [id](const Unit &u) { return u.getId() == id; })
               + std::count_if(sortie.fallen.begin(), sortie.fallen.end(),
                               [id](const Fallen &f) { return f.unitId == id; });
    };
    auto isMember = [&members](int id) { return std::find(members.begin(), members.end(), id) != members.end(); };

    for (const Unit &u : sortie.climbers)
        if (!isMember(u.getId()))
            throw std::runtime_error("Unit " + std::to_string(u.getId()) + " is not in " + team.getName()
                                     + where);
    for (const Fallen &f : sortie.fallen)
        if (!isMember(f.unitId))
            throw std::runtime_error("Unit " + std::to_string(f.unitId) + " is not in " + team.getName()
                                     + where);
    for (int id : members)
    {
        const auto n = times(id);
        if (n == 0)
            throw std::runtime_error("Unit " + std::to_string(id) + " of " + team.getName()
                                     + " is neither alive nor fallen" + where);
        if (n > 1)
            throw std::runtime_error("Unit " + std::to_string(id) + " of " + team.getName()
                                     + " is carried more than once" + where);
    }
}

void returnSortie(const Sortie &sortie, bool cleared, Team &team, Roster &roster, GameState &state)
{
    checkCarriesItsParty(sortie, team);
    // Nobody left to carry it down: what the floor paid them stays up there (question 4 of the
    // 2026-12-16 debate, decided 2026-12-19). Only a floor taken pays, so this is a floor taken.
    const bool unclaimed = sortie.climbers.empty() && sortie.essence > 0;
    if (!unclaimed)
        state.essence += sortie.essence;
    for (const Fallen &f : sortie.fallen)
    {
        state.necropolis.addRecord(f.record);
        roster.removeUnitById(f.unitId);
    }
    for (const Unit &u : sortie.climbers)
        if (roster.contains(u.getId()))
            roster.findUnitById(u.getId()) = u;
    team.purgeDeadMembers(roster);
    if (cleared && sortie.floor > state.highestFloor)
        state.highestFloor = sortie.floor;

    std::cout << std::endl;
    std::cout << "=== Sortie " << sortie.number << ": " << team.getName() << ", floor " << sortie.floor
              << " ===" << std::endl;
    std::cout << std::endl;
    std::cout << sortie.chronicle;
    std::cout << std::endl;
    if (!sortie.fallen.empty())
    {
        for (const Fallen &f : sortie.fallen)
            std::cout << f.record.name << "'s name is cut into the Necropolis." << std::endl;
        std::cout << std::endl;
    }
    std::cout << (cleared ? "=== Floor taken ===" : "=== Floor held them ===")
              << std::endl;
    std::cout << "Tower record: floor " << state.highestFloor
              << "  |  Essence: " << state.essence << std::endl;
    if (unclaimed)
        std::cout << "What the floor paid them stays up there, with them." << std::endl;
    if (!team.getMembersIds().empty())
    {
        // Only if it is true (6c-4): a party back whole is not carrying anything.
        const std::vector<int> &back = team.getMembersIds();
        if (std::any_of(back.begin(), back.end(), [&roster](int id) { return isWounded(roster.findUnitById(id)); }))
            std::cout << "They come back down still carrying their wounds. Only rest away from"
                      << " the tower will mend them." << std::endl;
        team.printTeam(roster, {}); // they are back: the figures are theirs again
    }
    else // nobody to list: the tower speaks where the survivors would be (Girquell, 2026-12-18)
        std::cout << "No one came back to tell it. The tower remembers." << std::endl;
}

bool resolveSortie(const Sortie &sortie, Team &team, Roster &roster, GameState &state,
                   const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries)
{
    Sortie s = sortie;      // the caller's stays untouched: looking twice gives the same answer
    StepResult result;
    do
    {
        result = advanceSortie(s, team, roster, state, encounters, injuries);
    } while (result == StepResult::Ongoing);

    const bool cleared = result == StepResult::Cleared;
    returnSortie(s, cleared, team, roster, state);
    return cleared;
}

void advanceClock(GameState &state, long long realNow)
{
    if (realNow <= state.lastSeen)
        return;
    state.clock += (realNow - state.lastSeen) * state.scaleThisRun.value_or(state.scale);
    state.lastSeen = realNow;
}

void applyTimeScale(GameState &state, const char *variable, bool returning, const RealClock &realNow)
{
    if (!returning)
    {
        state.scale = chooseTimeScale(variable, std::nullopt);
        return;
    }
    if (variable == nullptr)
        return;
    const int thisRun = chooseTimeScale(variable, state.scale);  // a bad one throws before anything moves
    advanceClock(state, realNow());                               // the time closed, at the game's scale
    state.scaleThisRun = thisRun;
}

std::optional<Sortie> launchSortie(int partyIndex, const Team &team, const Roster &roster,
                                    GameState &state, std::mt19937 &rng, const RealClock &realNow)
{
    if (team.getMembersIds().empty())
    {
        std::cout << "No units in the team. Assemble a team first." << std::endl;
        return std::nullopt;
    }

    std::cout << std::endl;
    team.printTeam(roster, {}); // a party in the tower is never sent again (main checks partyIsAway)

    int startFloor = 1;
    if (state.highestFloor > 0)
    {
        std::cout << "Start from floor? [1-" << state.highestFloor + 1
                  << "]" << std::endl;
        startFloor = readChoice();
        if (startFloor < 1 || startFloor > state.highestFloor + 1)
            startFloor = 1;
    }

    // What the player knows of the floor, read before the floor's own objective can be rolled: the
    // estimate comes from this and nothing else.
    const std::optional<Objective> known = knownObjective(startFloor, state);
    const int estimate = estimateMinutes(known);
    Objective objective = objectiveFor(startFloor, state, rng);

    auto scouted = state.floorReports.find(startFloor);
    if (startFloor <= state.highestFloor)
    {
        printForecast(teamPower(partyOf(team, roster)), objective.difficulty);
    }
    else if (scouted != state.floorReports.end() && scouted->second.sawDanger)
    {
        std::cout << scouted->second.scout << " went up and came back. By their account:" << std::endl;
        if (known)
            std::cout << "  " << describeObjective(*known) << std::endl;
        printForecast(teamPower(partyOf(team, roster)) + scouted->second.bias, objective.difficulty);
    }
    else
    {
        std::cout << "No one has stood on floor " << startFloor
                  << ". What waits there is a guess." << std::endl;
    }

    // Who is still mending, and how long the slowest would take left at home (6c-4). Told, never asked:
    // sending them wounded is the player's choice. They are as rest left them at state.rested.
    std::vector<std::string> mending;
    long long wholeAt = 0;
    for (int id : team.getMembersIds())
    {
        const Unit &u = roster.findUnitById(id);
        if (!isWounded(u))
            continue;
        mending.push_back(u.getName());
        wholeAt = std::max(wholeAt, mendsAt(u, state.rested));
    }
    if (!mending.empty())
        std::cout << namesOf(mending) << (mending.size() == 1 ? " is" : " are")
                  << " still mending. Left to rest, they would be mended " << mendPhrase(wholeAt, state)
                  << "." << std::endl;

    // What they reckon as they go is what the waiting list will count down from: the same number,
    // kept on the sortie.
    std::cout << "They reckon on being back " << waitPhrase(60LL * estimate, scaleNow(state)) << "." << std::endl;
    std::cout << "Send them in? [1] Yes  [2] Hold back" << std::endl;
    if (readChoice() != 1)
    {
        std::cout << "They stay in the doorway. Nothing is spent." << std::endl;
        return std::nullopt;
    }

    // As they go, not as the dialogue opened: the player may have taken their time over it. And
    // through the game clock, so that a computer clock wound back cannot send them out "before" now.
    advanceClock(state, realNow());

    Sortie sortie;
    sortie.number       = ++state.incursionCount; // only now: holding back must not spend one
    sortie.partyIndex   = partyIndex;
    sortie.floor        = startFloor;
    sortie.leftAt       = state.clock;
    sortie.estimate     = estimate;
    if (scouted != state.floorReports.end())
        sortie.report   = scouted->second;
    sortie.seed         = static_cast<unsigned int>(rng());
    // The number is said now, so the player has it to look for in the waiting list, the heading and
    // the graves (decided 2026-12-16).
    std::cout << team.getName() << " sets out. Sortie " << sortie.number << "." << std::endl;
    return sortie;
}

bool partyIsAway(const GameState &state, int partyIndex)
{
    for (const Sortie &s : state.sorties)
        if (s.partyIndex == partyIndex)
            return true;
    return false;
}

bool unitIsAway(const GameState &state, const Barracks &barracks, int unitId)
{
    int party = barracks.teamOfUnit(unitId);
    return party >= 0 && partyIsAway(state, party);
}

void inspectUnits(const Roster &roster, const GameState &state, const Barracks &barracks)
{
    while (true)
    {
        std::cout << "Inspect a unit? (unit id, or 0 to return)" << std::endl;
        int id = readChoice();
        if (id == 0)
            return;
        if (roster.contains(id))
        {
            const Unit &u = roster.findUnitById(id);
            const bool inTower = unitIsAway(state, barracks, id);
            // Nobody mends in the tower, and the sheet there is as they left: a time only for one at home.
            std::string wounds;
            if (!inTower && isWounded(u))
                wounds = "should mend " + mendPhrase(mendsAt(u, state.rested), state);
            u.printUnit(inTower, wounds);
        }
        else
            std::cout << "No one by that id is on the roster." << std::endl;
    }
}

std::vector<int> awayUnitIds(const GameState &state, const Barracks &barracks){
    std::vector<int> ids;
    for (const Sortie &s : state.sorties) 
    {
        const Team &team = barracks.at(s.partyIndex);
        for (int id : team.getMembersIds())
            ids.push_back(id);
    }
    return ids;
}

void disbandParty(Postings &postings, GameState &state, int index){
    if (partyIsAway(state, index))
        throw std::runtime_error(postings.barracks().at(index).getName()
                                 + " is in the tower and cannot be disbanded.");
    postings.disband(index);

    for(Sortie &s : state.sorties)
        if (s.partyIndex > index)
            s.partyIndex--;
}

// The grid rest is counted on, in game seconds: one HP for each P that begins.
static const long long REST_PERIOD = 60LL * REST_MINUTES_PER_HP;

// What a unit at home mends between game seconds `from` and `to`, before the cap. On one grid for
// everybody, so that resting to b and then to c gives what resting to c gives: counting (to - from) / P
// on each call instead would lose what is left over every time, and a game that looks often enough
// would never mend at all.
static long long restGain(long long from, long long to)
{
    return to / REST_PERIOD - from / REST_PERIOD;
}

long long mendsAt(const Unit &unit, long long rested)
{
    const Stats s = unit.getStats();
    return (rested / REST_PERIOD + (s.getMaxHealth() - s.getHealth())) * REST_PERIOD;
}

void restUntil(Roster &roster, GameState &state, const Barracks &barracks, long long t)
{
    if (t < state.rested)
        throw std::logic_error("restUntil: rest is counted to " + std::to_string(state.rested)
                               + ", after " + std::to_string(t));
    roster.mend(restGain(state.rested, t), awayUnitIds(state, barracks));
    state.rested = t;
}

void catchUp(Postings &postings, Roster &roster, GameState &state,
            const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries,
            std::mt19937 &rng, const RealClock &realNow)
{
    advanceClock(state, realNow());

    // 1. Every call each sortie owes by now. Nothing at home can reach a party that is out, so playing
    //    one sortie's steps before another comes home changes nothing up there.
    for (Sortie &s : state.sorties)
    {
        const Team &team = postings.barracks().at(s.partyIndex);
        while (s.result == StepResult::Ongoing && state.clock >= nextCallAt(s))
            advanceSortie(s, team, roster, state, encounters, injuries);
    }

    // 2. Every sortie that is over and back by now, in the order they are back.
    std::vector<Sortie> back;
    for (const Sortie &s : state.sorties)
    {
        if (s.result != StepResult::Ongoing && state.clock >= returnAt(s))
            back.push_back(s);
    }

    std::stable_sort(back.begin(), back.end(),
                    [](const Sortie &a, const Sortie &b)
                    {
                        if (returnAt(a) != returnAt(b))
                            return returnAt(a) < returnAt(b);
                        return a.number < b.number; // back at the same moment: whoever left first
                    });

    // The run's first look at the tower tells what happened while the game was closed: if that is more
    // than one return, it says so before the first, so a wall of them does not come unannounced.
    if (!state.caughtUpThisRun && back.size() >= 2)
    {
        std::cout << std::endl;
        std::cout << "While you were away, " << back.size() << " sorties came to an end." << std::endl;
    }
    state.caughtUpThisRun = true;

    for (const Sortie &s : back)
    {
        // Home rests up to the moment they are back, while they are still in state.sorties and so
        // left out: they rest from returnAt on, not from the climb, and not from this call. Before the
        // camp's tick, which a knock near the maximum does not commute with.
        restUntil(roster, state, postings.barracks(), returnAt(s));
        Team &team = postings.party(s.partyIndex);
        state.sorties.erase(std::remove_if(state.sorties.begin(), state.sorties.end(),
                                        [&s](const Sortie &sortie)
                                        { return sortie.partyIndex == s.partyIndex;}),
                            state.sorties.end());
        returnSortie(s, s.result == StepResult::Cleared, team, roster, state);
        // The camp's news comes under its own heading, after this return; a quiet tick gets none.
        const std::vector<std::string> camp = postings.tickCamp(roster, injuries, rng);
        if (!camp.empty())
        {
            std::cout << std::endl;
            std::cout << "=== Meanwhile, at the training camp ===" << std::endl;
            for (const std::string &line : camp)
                std::cout << "  " << line << std::endl;
        }
    }

    // 3. And up to now, always, whether anyone came back or not.
    restUntil(roster, state, postings.barracks(), state.clock);
}

void printSorties(const GameState &state, const Barracks &barracks)
{
    if (state.sorties.empty())
        return;

    std::cout << std::endl;
    for (const Sortie &s : state.sorties)
        std::cout << "  Sortie " << s.number << ": " << barracks.at(s.partyIndex).getName()
                  << " went up to floor " << s.floor << ". "
                  << waitLineOf(s.estimate, s.leftAt, state.clock, scaleNow(state)) << std::endl;
}

std::vector<Encounter> loadEncounters(const std::string &path)
{
    std::vector<Encounter> encounters;
    std::ifstream file(path);
    std::string line;

    while (std::getline(file, line))
    {
        if (line.empty())
            continue;

        size_t pos = line.find('|');
        if (pos == std::string::npos)
            throw std::runtime_error("Malformed line in " + path + ": " + line);

        std::string description = line.substr(0, pos);
        std::string cause = line.substr(pos + 1);

        encounters.push_back({description, cause});
    }
    if (encounters.empty())
        throw std::runtime_error("Encounter bank is empty or file not found: " + path);
    return encounters;
}