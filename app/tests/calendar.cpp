// The calendar of a sortie (6c-3b): every step of a floor costs time, and the party is back when the
// steps they played and the way down say so -- not after a flat length per floor. Uses the real
// encounters and injuries, so it runs from a directory with resources/ in it, like the other tests.
//
//   1. steps     -- a floor 1 Hold of 3 rounds, sent at game second 0 (and floor 2, entered as soon). Entering is call 0 and costs
//                   nothing, after the 30-minute march up: not entered at 29:59, entered at 30:00.
//                   Each round is owed 30 game minutes after the one before it, so the last of the
//                   three is played at 2:00:00 and the floor is taken then -- and the party is still
//                   out: it is back at returnAt, not a second before.
//   2. over      -- advanceSortie on a sortie that is over throws std::logic_error and changes nothing.
//   3. returnAt  -- by hand. Alive: the end of the last step, plus the march down, plus 30 minutes
//                   times the wounded over the party's size (rule A). Wiped: the news comes at the
//                   later of the estimate plus 30 minutes and the end of the last step plus an hour.
//                   A sortie still going has no returnAt, and asking throws.
//   4. order     -- two sorties back in the same catchUp come home in the order of returnAt, not the
//                   order they left: a long Hold on floor 1 sent first is back after a one-round Hold
//                   on floor 2 sent at the same moment.
//   5. jump      -- the same two sorties played minute by minute, with a save and a load every seven
//                   minutes, or in one jump of a year, print the same and leave the same roster -- but
//                   for the line the jump starts with, as both come back in the run's first call
//                   (6c-3c): "While you were away, 2 sorties came to an end." With rest (6c-4): one goes
//                   up wounded and comes back so, one waits at home wounded, and the camp's trainees
//                   level up and take a knock on the returns; six hours on, with nobody whole yet, one
//                   jump leaves the same roster as minute by minute and as the saves and loads.
//   6. known     -- knownObjective: the floor's own objective if it has been climbed, the scout's
//                   claim if one came back having seen it, and nothing otherwise. The estimate is
//                   2 * 30 + 30 * the typical steps: Hold and Rescue their rounds, Slay 3, Retrieve 2,
//                   nothing known 4. launchSortie stores what was known, not what the floor is.
//   7. save      -- version 4 (5 since 6c-4): played and result are kept, and a sortie continues as if never saved.
//                   A version 4 save refuses a sortie without played or result, with an unknown result,
//                   with an estimate of 0, or with a count that does not fit its mission (a Hold's
//                   round, a Retrieve's passes), or carrying essence on a floor not taken -- going,
//                   lost or not entered (QA, #27). An older save
//                   with a sortie already on its floor refuses (the game never wrote one); one without
//                   loads, not entered and going.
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

static const std::string DIR = "calendar_work/";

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

static std::string replaceFirst(std::string text, const std::string &from, const std::string &to)
{
    const size_t at = text.find(from);
    if (at == std::string::npos)
        throw std::logic_error("not in the save: " + from);
    return text.replace(at, from.size(), to);
}

// Anselm in Party 1 and, with two, Brannoc in Party 2: strong enough that a Hold of difficulty 5 never
// hurts them. Floor 1 is a Hold of `rounds` rounds; floor 2, when there are two, a Hold of one round,
// and the record is 1 so that the dialogue lets a party choose it. The game clock starts at 0 at real
// second 1000.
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

    explicit World(int rounds = 3, int parties = 1)
    {
        const char *names[] = {"Anselm", "Brannoc"};
        for (int p = 0; p < parties; ++p)
        {
            Unit unit(p + 1);
            unit.setName(names[p]);
            unit.setStats(Stats(500, 500, 500, 500));
            roster.addUnit(unit);
            postings.assignToParty(p + 1, postings.createParty("Party " + std::to_string(p + 1)), roster);
        }
        state.nextUnitId = parties + 1;
        state.floorObjectives[1] = Objective{ObjectiveType::Hold, 5, rounds};
        if (parties > 1)
        {
            state.floorObjectives[2] = Objective{ObjectiveType::Hold, 5, 1};
            state.highestFloor = 1;
        }
        state.lastSeen = 1000;
    }

    // Sends a party at real second `now`, to `floor` (asked only once the record is above 0).
    void send(long long now, int party = 0, int floor = 1)
    {
        realTime = now;
        std::optional<Sortie> sortie;
        const std::string keys = (state.highestFloor > 0 ? std::to_string(floor) + "\n" : std::string()) + "1\n";
        std::string error;
        captured(keys, [&] {
            sortie = launchSortie(party, postings.barracks().at(party), roster, state, rng, realClock);
        }, error);
        check(error.empty() && sortie.has_value(), "launchSortie does not send them: " + error);
        if (sortie)
            state.sorties.push_back(*sortie);
    }

    // catchUp at real second `now`; returns whether that party is still out.
    bool outAfter(long long now, int party = 0)
    {
        realTime = now;
        std::string error;
        printed += captured("", [&] {
            catchUp(postings, roster, state, encounters, injuries, rng, realClock);
        }, error);
        check(error.empty(), "catchUp throws: " + error);
        return partyIsAway(state, party);
    }

    const Sortie *sortieOf(int party) const
    {
        for (const Sortie &s : state.sorties)
            if (s.partyIndex == party)
                return &s;
        return nullptr;
    }

    std::string saveText(const std::string &name) const
    {
        saveGame(DIR + name, state, roster, postings.barracks(), postings.camp());
        return readAll(DIR + name);
    }

    // Saved and loaded again, as quitting and coming back would: everything the save keeps, and the
    // rest (the encounters, the injuries, the rng at home) as it was.
    void reload(const std::string &name)
    {
        saveText(name);
        GameState loaded;
        Roster roster2;
        Barracks barracks;
        TrainingCamp camp;
        check(loadGame(DIR + name, loaded, roster2, barracks, camp), "reload: the save is not there");
        state = loaded;
        roster = roster2;
        std::vector<Postings::Moved> moved2;
        postings = Postings::fromSave(barracks, camp, state, moved2);
    }

    std::string roll() const
    {
        std::string out;
        for (const Unit &u : roster.units())
            out += std::to_string(u.getId()) + ":" + std::to_string(u.getStats().getHealth()) + "/"
                   + std::to_string(u.getLevel()) + "/" + std::to_string(u.getExperience()) + " ";
        return out + "essence " + std::to_string(state.essence) + " record " + std::to_string(state.highestFloor);
    }
};

// The save without its rested line, which nothing before version 5 wrote (6c-4).
static std::string withoutRested(std::string text)
{
    const size_t at = text.find("\nrested ");
    if (at == std::string::npos)
        throw std::logic_error("not in the save: rested");
    return text.erase(at, text.find('\n', at + 1) - at);
}

// What loading `text` gives: "loaded" or the error.
static std::string outcomeOf(const std::string &text, GameState *into = nullptr)
{
    const std::string path = DIR + "load.txt";
    std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
    GameState state;
    Roster roster;
    Barracks barracks;
    TrainingCamp camp;
    try
    {
        const bool loaded = loadGame(path, state, roster, barracks, camp);
        if (into)
            *into = state;
        return loaded ? "loaded" : "no save";
    }
    catch (const std::runtime_error &e)
    {
        return std::string("runtime_error: ") + e.what();
    }
    catch (const std::exception &e)
    {
        return std::string("other: ") + e.what();
    }
}

static const long long MIN = 60;

static void steps()
{
    World w;
    w.send(1000);
    const Sortie *s = w.sortieOf(0);
    check(s && s->leftAt == 0 && s->played == 0 && s->result == StepResult::Ongoing,
          "steps: the sortie does not leave at 0, not entered and going");

    w.outAfter(1000 + 30 * MIN - 1);
    s = w.sortieOf(0);
    check(s && s->played == 0 && !s->fs, "steps: entered before the 30-minute march up is over");
    w.outAfter(1000 + 30 * MIN);
    s = w.sortieOf(0);
    check(s && s->played == 1 && s->fs, "steps: not entered when the march up is over");

    w.outAfter(1000 + 60 * MIN - 1);
    s = w.sortieOf(0);
    check(s && s->played == 1, "steps: the first round is played before its 30 minutes are up");
    w.outAfter(1000 + 60 * MIN);
    s = w.sortieOf(0);
    check(s && s->played == 2, "steps: the first round is not played 30 minutes after entering");

    w.outAfter(1000 + 120 * MIN - 1);
    s = w.sortieOf(0);
    check(s && s->played == 3 && s->result == StepResult::Ongoing,
          "steps: a second before the third round, two rounds are not all that has been played");
    const bool out = w.outAfter(1000 + 120 * MIN);
    s = w.sortieOf(0);
    check(out && s && s->played == 4 && s->result == StepResult::Cleared,
          "steps: the third round does not take the floor at 2:00:00 with the party still up there");
    if (!s)
        return;

    const long long back = returnAt(*s);
    check(back >= 150 * MIN && back <= 180 * MIN,
          "steps: back at game second " + std::to_string(back) + ", not within the march down after 2:00:00");
    check(w.outAfter(1000 + back - 1), "steps: back a second before returnAt");
    check(!w.outAfter(1000 + back), "steps: not back at returnAt");
    check(w.printed.find("=== Sortie 1: Party 1, floor 1 ===") != std::string::npos,
          "steps: the return is not told");

    // The march does not grow with the floor: floor 2 is entered at 30:00 too.
    World two(3, 2);
    two.send(1000, 1, 2);
    two.outAfter(1000 + 30 * MIN - 1, 1);
    s = two.sortieOf(1);
    check(s && s->played == 0, "steps: floor 2 entered before 30:00");
    two.outAfter(1000 + 30 * MIN, 1);
    s = two.sortieOf(1);
    check(s && s->played == 1, "steps: floor 2 not entered at 30:00, so the march grows with the floor");
}

static void over()
{
    World w;
    w.send(1000);
    w.outAfter(1000 + 120 * MIN);
    const Sortie *s = w.sortieOf(0);
    check(s && s->result == StepResult::Cleared, "over: the floor is not taken at 2:00:00");
    if (!s)
        return;
    Sortie copy = *s;
    std::string kind;
    try
    {
        advanceSortie(copy, w.postings.barracks().at(0), w.roster, w.state, w.encounters, w.injuries);
    }
    catch (const std::logic_error &)
    {
        kind = "logic_error";
    }
    catch (const std::exception &)
    {
        kind = "other";
    }
    check(kind == "logic_error", "over: advanceSortie on a sortie that is over does not throw std::logic_error");
    check(copy.played == s->played && copy.result == s->result && copy.chronicle == s->chronicle,
          "over: the refused call changed the sortie");
}

static Unit unitWith(int id, int health)
{
    Unit u(id);
    u.setName("U" + std::to_string(id));
    u.setStats(Stats(100, 100, 10, 10));
    if (health < 100)
        u.takeDamage(100 - health);
    return u;
}

static void returnTimes()
{
    Sortie s;
    s.leftAt = 1000;
    s.estimate = 180;
    s.played = 4;                       // in, and three steps: the last ends at 30 + 90 minutes
    s.result = StepResult::Cleared;
    s.climbers = {unitWith(1, 100), unitWith(2, 100)};
    check(returnAt(s) == 1000 + 150 * MIN, "returnAt: two unhurt, not back 30 minutes after the last step");

    s.climbers = {unitWith(1, 100), unitWith(2, 40)};
    check(returnAt(s) == 1000 + 165 * MIN, "returnAt: one wounded of two does not add 15 minutes: "
                                                + std::to_string((returnAt(s) - 1000) / MIN));
    s.fallen = {Fallen{3, DeathRecord{}}};
    check(returnAt(s) == 1000 + 160 * MIN, "returnAt: one wounded of a party of three does not add 10 minutes: "
                                                + std::to_string((returnAt(s) - 1000) / MIN));
    s.result = StepResult::Lost;
    check(returnAt(s) == 1000 + 160 * MIN, "returnAt: a floor lost with someone alive does not come down the same way");

    // Wiped early: the estimate plus 30 is later than the end plus an hour.
    s.climbers.clear();
    s.played = 2;
    check(returnAt(s) == 1000 + 210 * MIN, "returnAt: a wipe at 1:00:00 is not told at the estimate plus 30: "
                                                + std::to_string((returnAt(s) - 1000) / MIN));
    // Wiped late: the end plus an hour is later.
    s.played = 9;
    check(returnAt(s) == 1000 + 330 * MIN, "returnAt: a wipe at 4:30:00 is not told an hour after: "
                                                + std::to_string((returnAt(s) - 1000) / MIN));

    s.result = StepResult::Ongoing;
    bool threw = false;
    try
    {
        returnAt(s);
    }
    catch (const std::logic_error &)
    {
        threw = true;
    }
    check(threw, "returnAt: a sortie still going has a return time");
}

static void order()
{
    World w(6, 2);
    w.send(1000, 0, 1);  // six rounds: in at 0:30, the last at 3:30, back at 4:00 at the earliest
    w.send(1000, 1, 2);  // one round: in at 0:30, the round at 1:00, back by 2:00
    check(w.state.sorties.size() == 2, "order: both parties are not out");
    w.outAfter(1000 + 365LL * 24 * 3600);
    const size_t one = w.printed.find("=== Sortie 1: Party 1, floor 1 ===");
    const size_t two = w.printed.find("=== Sortie 2: Party 2, floor 2 ===");
    check(one != std::string::npos && two != std::string::npos && two < one,
          "order: the one-round Hold sent at the same moment is not home first");
    check(w.state.sorties.empty(), "order: a year on, somebody is still out");
}

// The seed of home's rng in the jump: the first whose two camp ticks knock a trainee at least once
// (2 % a trainee a tick). If the game draws differently one day, the jump says the knock is gone
// rather than passing without it: find the new first seed and put it here.
static const unsigned int JUMP_SEED = 8;

// Rest in the jump (6c-4): Anselm goes up wounded, so he comes back so; Hazel waits at home wounded;
// and Dagny, a trainer of level 10, has five trainees who level up on every tick (+10 to health and to
// its maximum) and may take a knock there. What rest does with all of them must not depend on how often
// the game looks either.
static void woundAndTrain(World &w)
{
    w.rng.seed(JUMP_SEED);
    w.roster.findUnitById(1).setStats(Stats(200, 500, 500, 500));
    Unit hazel(3);
    hazel.setName("Hazel");
    hazel.setStats(Stats(300, 500, 10, 10));
    w.roster.addUnit(hazel);
    Unit dagny(4);
    dagny.setName("Dagny");
    dagny.setLevel(10);
    w.roster.addUnit(dagny);
    w.postings.addTrainer(4, w.roster);
    const char *trainees[] = {"Edric", "Fenna", "Gale", "Hob", "Ida"};
    for (int i = 0; i < 5; ++i)
    {
        Unit t(5 + i);
        t.setName(trainees[i]);
        w.roster.addUnit(t);
        w.postings.assignTrainee(4, 5 + i, w.roster);
    }
    w.state.nextUnitId = 10;
}

static void jump()
{
    World minute(6, 2), cut(6, 2), six(6, 2), year(6, 2);
    for (World *w : {&minute, &cut, &six, &year})
    {
        woundAndTrain(*w);
        w->send(1000, 0, 1);
        w->send(1000, 1, 2);
    }
    for (long long m = 1; m <= 6 * 60; ++m)
    {
        minute.outAfter(1000 + m * MIN);
        cut.outAfter(1000 + m * MIN);
        if (m % 7 == 0)
            cut.reload("cut.txt");
    }
    // Six hours on, both back, and nobody whole yet: what rest has done is in the roster.
    six.outAfter(1000 + 6 * 60 * MIN);
    check(six.state.sorties.empty(), "jump: somebody is still out six hours on");
    check(six.printed.find("takes a hard knock") != std::string::npos && six.printed.find("reaches level") != std::string::npos,
          "jump: the camp's ticks do not knock a trainee and raise a level, so the case proves nothing (JUMP_SEED)");
    check(six.roster.findUnitById(1).getStats().getHealth() < 500 && six.roster.findUnitById(3).getStats().getHealth() < 500,
          "jump: Anselm or Hazel is whole six hours on, so rest is not what the roster shows");
    check(minute.roll() == six.roll() && cut.roll() == six.roll(),
          "jump: six hours on, the roster is not the same: " + minute.roll() + " | " + cut.roll() + " | " + six.roll());

    const long long later = 1000 + 365LL * 24 * 3600;
    minute.outAfter(later);
    cut.outAfter(later);
    year.outAfter(later);
    check(minute.state.sorties.empty() && cut.state.sorties.empty() && year.state.sorties.empty(),
          "jump: somebody is still out a year on");
    const std::string away = "\nWhile you were away, 2 sorties came to an end.\n";
    check(year.printed.compare(0, away.size(), away) == 0,
          "jump: both back in the run's first call, the jump does not start with \"While you were away\"");
    const std::string told = year.printed.compare(0, away.size(), away) == 0 ? year.printed.substr(away.size())
                                                                             : year.printed;
    check(minute.printed == told, "jump: minute by minute does not print what one jump prints");
    check(cut.printed == told, "jump: with a save and a load every seven minutes, it does not print the same");
    check(minute.roll() == year.roll() && cut.roll() == year.roll(),
          "jump: the roster is not the same: " + minute.roll() + " | " + cut.roll() + " | " + year.roll());
}

static void known()
{
    GameState state;
    state.highestFloor = 5;
    state.floorObjectives[3] = Objective{ObjectiveType::Slay, 40, 0};
    state.floorObjectives[6] = Objective{ObjectiveType::Slay, 70, 0};
    Report report;
    report.scout = "Ysolde";
    report.scoutId = 9;
    report.sawObjective = true;
    report.sawDanger = true;
    report.claimed = Objective{ObjectiveType::Hold, 66, 4};
    state.floorReports[6] = report;
    Report blind = report;
    blind.sawObjective = false;
    state.floorReports[7] = blind;
    state.floorObjectives[7] = Objective{ObjectiveType::Hold, 80, 8};

    const std::optional<Objective> climbed = knownObjective(3, state);
    check(climbed && climbed->type == ObjectiveType::Slay && climbed->difficulty == 40,
          "known: a climbed floor does not give its own objective");
    const std::optional<Objective> scouted = knownObjective(6, state);
    check(scouted && scouted->type == ObjectiveType::Hold && scouted->rounds == 4,
          "known: a scouted floor does not give what the scout claimed, even if it is not so");
    check(!knownObjective(7, state), "known: a scout who did not see the mission makes it known");
    check(!knownObjective(8, state), "known: a floor nobody has seen is known");

    check(estimateMinutes(Objective{ObjectiveType::Hold, 10, 4}) == 180, "known: Hold of 4 is not 60 + 120");
    check(estimateMinutes(Objective{ObjectiveType::Rescue, 10, 2}) == 120, "known: Rescue of 2 is not 60 + 60");
    check(estimateMinutes(Objective{ObjectiveType::Slay, 10, 0}) == 150, "known: Slay is not 60 + 90");
    check(estimateMinutes(Objective{ObjectiveType::Retrieve, 10, 0}) == 120, "known: Retrieve is not 60 + 60");
    check(estimateMinutes(std::nullopt) == 180, "known: nothing known is not 60 + 120");

    // At the door: a new floor that is really a Hold of 8 is expected like any unknown floor.
    World unknown(8);
    unknown.send(1000);
    check(unknown.sortieOf(0) && unknown.sortieOf(0)->estimate == 180,
          "known: a new floor's real Hold of 8 reaches the estimate");
    // A climbed one is expected by what it is.
    World climbedWorld(8);
    climbedWorld.state.highestFloor = 1;
    climbedWorld.send(1000, 0, 1);
    check(climbedWorld.sortieOf(0) && climbedWorld.sortieOf(0)->estimate == 300,
          "known: a climbed Hold of 8 is not expected at 60 + 240");
    // A scouted one by what the scout said: a Slay, whatever it is.
    World scoutedWorld(8);
    Report says = report;
    says.claimed = Objective{ObjectiveType::Slay, 10, 0};
    scoutedWorld.state.floorReports[1] = says;
    scoutedWorld.send(1000);
    check(scoutedWorld.sortieOf(0) && scoutedWorld.sortieOf(0)->estimate == 150,
          "known: a floor the scout called a Slay is not expected at 60 + 90");
}

static void save()
{
    // On the floor, one round played: entered at 0:30, round 1 at 1:00.
    World w;
    w.send(1000);
    w.outAfter(1000 + 60 * MIN);
    const std::string onFloor = w.saveText("on_floor.txt");
    check(onFloor.rfind("version 5\n", 0) == 0, "save: not written as version 5");
    check(onFloor.find("\nplayed 2\nresult ongoing\n") != std::string::npos,
          "save: the sortie does not say played 2 and result ongoing");

    GameState loaded;
    check(outcomeOf(onFloor, &loaded) == "loaded" && loaded.sorties.size() == 1
              && loaded.sorties[0].played == 2 && loaded.sorties[0].result == StepResult::Ongoing,
          "save: played and result are not kept");

    // Over, and on the way down: kept, and back at the same second.
    World down;
    down.send(1000);
    down.outAfter(1000 + 120 * MIN);
    const Sortie *s = down.sortieOf(0);
    check(s && s->result == StepResult::Cleared, "save: the floor is not taken at 2:00:00");
    if (s)
    {
        const long long back = returnAt(*s);
        GameState again;
        const std::string text = down.saveText("down.txt");
        check(text.find("\nresult cleared\n") != std::string::npos, "save: a taken floor is not saved as cleared");
        check(outcomeOf(text, &again) == "loaded" && again.sorties.size() == 1
                  && again.sorties[0].result == StepResult::Cleared && returnAt(again.sorties[0]) == back,
              "save: the way down does not come back from the save at the same second");
    }

    auto refused = [&](const std::string &text, const std::string &word, const std::string &what) {
        const std::string outcome = outcomeOf(text);
        check(outcome.rfind("runtime_error: Save file", 0) == 0 && outcome.find(word) != std::string::npos,
              "save: " + what + " is not refused naming " + word + ": " + outcome);
    };
    refused(replaceFirst(onFloor, "played 2\n", ""), "played", "a sortie without played");
    refused(replaceFirst(onFloor, "result ongoing\n", ""), "result", "a sortie without result");
    refused(replaceFirst(onFloor, "result ongoing\n", "result won\n"), "won", "an unknown result");
    refused(replaceFirst(onFloor, "\nestimate 180\n", "\nestimate 0\n"), "estimate", "an estimate of 0");
    refused(replaceFirst(onFloor, "played 2\n", "played -1\n"), "played", "a negative played");
    refused(replaceFirst(onFloor, "played 2\n", "played 0\n"), "played", "played 0 on the floor");
    refused(replaceFirst(onFloor, "played 2\n", "played 3\n"), "played", "a Hold whose round is not its played");
    refused(replaceFirst(replaceFirst(onFloor, "played 2\n", "played 4\n"), "round 2\n", "round 4\n"),
            "played", "a Hold of 3 rounds still going after its fourth call");
    refused(replaceFirst(onFloor, "result ongoing\n", "result cleared\n"), "played",
            "a Hold of 3 rounds taken after one");

    // What a sortie carries is paid only as the floor is taken, in the call that takes it (QA, #27):
    // essence on a floor still going, or lost, is a save no game wrote.
    refused(replaceFirst(onFloor, "\nessence 0\nmission ", "\nessence 5\nmission "), "essence",
            "essence on a floor still going");
    if (s)
    {
        const std::string text = down.saveText("down.txt");
        const std::string lost = replaceFirst(text, "\nresult cleared\n", "\nresult lost\n");
        const size_t at = lost.find("\nessence ", lost.find("\n[sortie]\n"));
        const size_t end = at == std::string::npos ? at : lost.find('\n', at + 1);
        check(at != std::string::npos && lost.substr(at, end - at) != "\nessence 0",
              "save: the taken floor carries no essence to test with");
        const std::string unpaid = at == std::string::npos ? lost : lost.substr(0, at) + "\nessence 0" + lost.substr(end);
        check(outcomeOf(unpaid) == "loaded", "save: the same floor lost, with nothing paid, does not load: "
                                                 + outcomeOf(unpaid));
        refused(lost, "essence", "essence on a floor lost");
    }

    // A Retrieve's passes are its played calls but one.
    World search;
    search.state.floorObjectives[1] = Objective{ObjectiveType::Retrieve, 5, 0};
    search.send(1000);
    search.outAfter(1000 + 60 * MIN);
    const std::string searching = search.saveText("search.txt");
    check(searching.find("\nplayed 2\n") != std::string::npos && searching.find("\npasses 1\n") != std::string::npos,
          "save: a Retrieve one pass in is not saved as played 2 and passes 1");
    check(outcomeOf(searching) == "loaded", "save: a Retrieve one pass in does not load: " + outcomeOf(searching));
    refused(replaceFirst(searching, "\npasses 1\n", "\npasses 2\n"), "played", "a Retrieve whose passes are not its played but one");

    // Not entered yet: played 0. Saying it has played anything refuses.
    World door;
    door.send(1000);
    const std::string atDoor = door.saveText("door.txt");
    check(atDoor.find("\nplayed 0\nresult ongoing\n") != std::string::npos, "save: not entered is not played 0");
    refused(replaceFirst(atDoor, "played 0\n", "played 1\n"), "played", "a sortie that has played without a floor");
    refused(replaceFirst(atDoor, "result ongoing\n", "result lost\n"), "played", "a sortie over before it entered");
    refused(replaceFirst(atDoor, "result ongoing\n", "result ongoing\nessence 5\n"), "essence",
            "essence on a sortie that has not entered");

    // Older: one on its floor refuses, one at the door loads going.
    std::string old = replaceFirst(replaceFirst(withoutRested(onFloor), "version 5\n", "version 3\n"), "played 2\n", "");
    old = replaceFirst(old, "result ongoing\n", "");
    refused(old, "on its floor", "a version 3 save with a sortie on its floor");
    std::string oldDoor = replaceFirst(replaceFirst(withoutRested(atDoor), "version 5\n", "version 3\n"), "played 0\n", "");
    oldDoor = replaceFirst(oldDoor, "result ongoing\n", "");
    GameState fromOld;
    check(outcomeOf(oldDoor, &fromOld) == "loaded" && fromOld.sorties.size() == 1
              && fromOld.sorties[0].played == 0 && fromOld.sorties[0].result == StepResult::Ongoing,
          "save: a version 3 sortie at the door does not load not entered and going: " + outcomeOf(oldDoor));
    refused(replaceFirst(oldDoor, "\nestimate 180\n", "\nestimate 0\n"), "estimate", "a version 3 estimate of 0");
    refused(replaceFirst(old, "\nseed", "\nplayed 2\nseed"), "played", "a version 3 save with a played line");
}

int main()
{
    std::filesystem::create_directories(DIR);
    try
    {
        std::cout << "1. steps" << std::endl;
        steps();
        std::cout << "2. over" << std::endl;
        over();
        std::cout << "3. returnAt" << std::endl;
        returnTimes();
        std::cout << "4. order" << std::endl;
        order();
        std::cout << "5. jump" << std::endl;
        jump();
        std::cout << "6. known" << std::endl;
        known();
        std::cout << "7. save" << std::endl;
        save();
    }
    catch (const std::exception &e)
    {
        check(false, std::string("threw where it should not: ") + e.what());
    }
    std::cout << (failures == 0 ? "PASS" : "FAIL (" + std::to_string(failures) + ")") << std::endl;
    return failures == 0 ? 0 : 1;
}
