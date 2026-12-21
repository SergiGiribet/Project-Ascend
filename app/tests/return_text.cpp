// The return as the player reads it, and the graves (step 6 of the 2026-12-16 debate). NOT part of the
// game build (tasks.json compiles main.cpp and src/*.cpp only); it builds its own worlds in memory and
// never reads or writes app/save.txt. From the repo root, with build/ (ignored by git) as the scratch
// directory:
//
//   mkdir -p build/return_text && cp -r app/resources build/return_text/
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/return_text.cpp app/src/*.cpp -o build/return_text/return_text
//   (cd build/return_text && ./return_text)
//
// Exit 0 and "PASS" is the pass. It also writes return_text_screens.txt next to itself: one return with
// two or more fallen and somebody left, the Necropolis after it with a scout's grave added, and the
// Necropolis empty, colour codes left out.
//
// What was decided:
//   1. The return applies everything first, printing nothing, and only then tells it, in this order: a
//      neutral heading, "=== Sortie 7: Party 1, floor 3 ===", which gives nothing away; the chronicle;
//      one line per fallen, "<Name>'s name is cut into the Necropolis.", in the order they fell; the
//      result, with the record and the essence; when the floor was taken and nobody came back, "What
//      the floor paid them stays up there, with them." (question 4, 2026-12-19); and those who came
//      back, under "They come back down still carrying their wounds. ..." only if one of them is below
//      their maximum (6c-4, 2026-12-20) -- or, when nobody did, "No
//      one came back to tell it. The tower remembers." (Girquell, 2026-12-18). Nothing is saved and nothing
//      is read from the keyboard in between: by the first character printed, home has it all.
//   2. The graves are inscribed in the order they fell, behind those already there, and only the
//      sortie's own dead get a line.
//   3. A scout goes up without a sortie of their own, so their grave stores 0 and prints no number. A
//      party's grave says "(sortie N)".
//   4. An empty Necropolis says "The Necropolis is empty. No name has been written here... yet.",
//      which stays true while somebody has fallen up there and the party is not back.
//   6. A sortie that does not carry exactly its party -- never entered, a member missing or carried
//      twice, alive and fallen at once, or somebody who is not in the party -- is refused with
//      std::runtime_error before anything lands: nothing printed, home untouched.
//   7. A unit with no trait is wounded as "<Name> is wounded.", with the space -- it used to read
//      "Aldois wounded.". No unit in the game has no trait today (the Generator gives one or two, and
//      the injury that takes Reckless or Boaster away gives Alert), but the line must not depend on it.
//   5. Floor taken and nobody back: the record rises, but the essence stays up there (the debate's
//      question 4, decided 2026-12-19), and the return says so between the result and the tower's
//      line. taken_by_nobody.cpp checks the figures; here the text of that return is held to the same
//      order.
// Every case is counted, and any count at 0 means the case was not reached and fails the run.
//
// It only uses the public API, so it builds against the sources from before step 6 (60d2411) and
// fails there on the text, not on the build.
#include "Incursion.h"
#include "Postings.h"
#include "Utils.h"

#include <algorithm>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <sstream>

static int failures = 0;
static std::map<std::string, int> failedBy; // how many times each check failed, to sum up at the end

// `why` names the check and is what the summary counts; `when` and `detail` only go in the line shown.
// The first few failures of each check are shown, the rest only counted.
static void check(bool ok, const std::string &when, const std::string &why, const std::string &detail = "")
{
    if (ok)
        return;
    if (failedBy[why]++ < 3)
        std::cout << "  FAIL: " << (when.empty() ? std::string() : when + ": ") << why << detail << std::endl;
    ++failures;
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

// Keeps what is written to it, and runs `first` once, just before the first character arrives.
class FirstWrite : public std::streambuf
{
public:
    explicit FirstWrite(std::function<void()> first) : first_(std::move(first)) {}
    const std::string &text() const { return text_; }

protected:
    int overflow(int c) override
    {
        fire();
        if (c != traits_type::eof())
            text_.push_back(static_cast<char>(c));
        return traits_type::not_eof(c);
    }
    std::streamsize xsputn(const char *s, std::streamsize n) override
    {
        fire();
        text_.append(s, static_cast<size_t>(n));
        return n;
    }

private:
    void fire()
    {
        if (!fired_)
        {
            fired_ = true;
            first_();
        }
    }
    std::function<void()> first_;
    bool fired_ = false;
    std::string text_;
};

static const std::string EMPTY_NECROPOLIS = "The Necropolis is empty. No name has been written here... yet.\n";
static const std::string NOBODY_BACK = "No one came back to tell it. The tower remembers.\n";
static const std::string STAYS = "What the floor paid them stays up there, with them.\n";
static const std::string COME_BACK =
    "They come back down still carrying their wounds. Only rest away from the tower will mend them.\n";

static Unit makeUnit(int id, const std::string &name, int hp, int strength, const std::vector<std::string> &traits)
{
    Unit unit(id);
    unit.setName(name);
    unit.setRace(2);
    unit.setStats(Stats(hp, 100, strength, strength));
    for (const std::string &t : traits)
        unit.addSkill(t);
    return unit;
}

// Home stays in the Bench; Party 1 climbs, two of them on their last legs. When `remembered`, the
// Necropolis already holds a grave from sortie 6, so a line for a grave that is not the sortie's shows.
// When `alone`, Party 1 is only Dina, far too strong for the floor and on 1 HP: she takes it, and any
// incident on the way out kills her -- the floor taken with nobody back.
struct World
{
    GameState state;
    Roster roster;
    std::vector<Postings::Moved> moved;
    Postings postings = Postings::fromSave(Barracks(), TrainingCamp(), state, moved);
    int party = -1;

    World(ObjectiveType type, int difficulty, unsigned seed, bool remembered, bool alone = false)
    {
        const int bench = postings.createParty("Bench");
        party = postings.createParty("Party 1");
        roster.addUnit(makeUnit(1, "Home", 100, 10, {}));
        postings.assignToParty(1, bench, roster);
        for (const Unit &u : {makeUnit(2, "Aldo", 20, 30, {"Reckless"}), makeUnit(3, "Beatrice", 20, 30, {"Alert"}),
                              makeUnit(4, "Ciro", 60, 30, {"Brave", "Greedy"}),
                              alone ? makeUnit(5, "Dina", 1, 500, {"Greedy"}) : makeUnit(5, "Dina", 100, 30, {"Curious"})})
        {
            roster.addUnit(u);
            if (!alone || u.getId() == 5)
                postings.assignToParty(u.getId(), party, roster);
        }
        state.nextUnitId = 6;
        state.highestFloor = 2;
        state.incursionCount = 6;
        const bool counted = type == ObjectiveType::Hold || type == ObjectiveType::Rescue;
        state.floorObjectives[3] = Objective{type, difficulty, counted ? 4 : 0};
        if (remembered)
            state.necropolis.addRecord(DeathRecord{"Odile Marsh", 2, "taken by an accident too strange to explain", 6,
                                                   {"Brave", "Greedy"}});
        Sortie sortie;
        sortie.number = ++state.incursionCount;
        sortie.partyIndex = party;
        sortie.floor = 3;
        sortie.seed = seed;
        state.sorties.push_back(sortie);
    }

    Team &team() { return postings.party(party); }
};

// Everything the return lands at home, as text, to tell before from after.
static std::string homeState(World &w)
{
    std::ostringstream s;
    s << "essence " << w.state.essence << ", record " << w.state.highestFloor << "\n";
    for (const DeathRecord &d : w.state.necropolis.records())
    {
        s << "grave " << d.name << " " << d.floorDied << " " << d.turn << " " << d.cause;
        for (const std::string &t : d.skills)
            s << " " << t;
        s << "\n";
    }
    for (const Unit &u : w.roster.units())
    {
        s << "unit " << u.getId() << " lv " << u.getLevel() << " xp " << u.getExperience() << " hp "
          << u.getStats().getHealth() << "/" << u.getStats().getMaxHealth() << " injuries " << u.getInjuries().size();
        for (const std::string &t : u.getSkills())
            s << " " << t;
        s << "\n";
    }
    s << "party";
    for (int id : w.postings.barracks().at(w.party).getMembersIds())
        s << " " << id;
    s << "\n";
    return s.str();
}

static size_t count(const std::string &text, const std::string &what)
{
    size_t n = 0;
    for (size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + what.size()))
        ++n;
    return n;
}

struct Counts
{
    int returns = 0, none = 0, one = 0, several = 0, allFallen = 0, takenByNobody = 0, takenBack = 0,
        heldBack = 0, remembered = 0, fallenWhileEmpty = 0, backWounded = 0, backWhole = 0;
};

static std::string dumpReturn;      // the first return with two or more fallen and somebody back
static std::string dumpNecropolis;  // that world's Necropolis once a scout has been lost too

// One scouting run: Home goes up alone to the floor above the record, the player saying yes. Returns what
// it printed; `lost` says whether the tower kept them.
static std::string sendScout(World &w, unsigned seed, bool &lost)
{
    std::istringstream yes("1\n");
    std::streambuf *oldIn = std::cin.rdbuf(yes.rdbuf());
    std::mt19937 rng(seed);
    const std::string said = captured([&] { runScoutMission(1, w.postings, w.roster, w.state, rng); });
    std::cin.rdbuf(oldIn);
    lost = !w.roster.contains(1);
    return said;
}

static void oneReturn(ObjectiveType type, int difficulty, unsigned seed, bool remembered, bool alone,
                      const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries, Counts &c)
{
    World w(type, difficulty, seed, remembered, alone);
    const std::string when = "type " + std::to_string(static_cast<int>(type)) + ", d" + std::to_string(difficulty)
                             + ", seed " + std::to_string(seed) + (remembered ? ", remembered" : "")
                             + (alone ? ", alone" : "");

    StepResult result = StepResult::Ongoing;
    for (int calls = 0; result == StepResult::Ongoing && calls < 100; ++calls)
    {
        result = advanceSortie(w.state.sorties.at(0), w.team(), w.roster, w.state, encounters, injuries);
        // 4. Somebody has fallen up there and home has heard nothing: the Necropolis is still empty, and
        //    says so truthfully.
        if (!remembered && !w.state.sorties.at(0).fallen.empty())
        {
            ++c.fallenWhileEmpty;
            check(captured([&] { w.state.necropolis.print(); }) == EMPTY_NECROPOLIS,
                  when, "with somebody fallen up there, the empty Necropolis is not the empty text");
        }
    }
    check(result != StepResult::Ongoing, when, "the floor never ended");
    const Sortie done = w.state.sorties.at(0);
    w.state.sorties.clear(); // as catchUp does before it plays the return
    const bool cleared = result == StepResult::Cleared;
    const size_t gravesBefore = w.state.necropolis.records().size();
    const int essenceBefore = w.state.essence;

    // 1. Applied, then told. The keyboard holds an answer nobody must take, and no save may appear.
    std::string atFirst;
    FirstWrite out([&] { atFirst = homeState(w); });
    std::istringstream keys("1\n");
    std::streambuf *oldOut = std::cout.rdbuf(&out);
    std::streambuf *oldIn = std::cin.rdbuf(keys.rdbuf());
    const bool savedBefore = static_cast<bool>(std::ifstream("save.txt"));
    returnSortie(done, cleared, w.team(), w.roster, w.state);
    std::cout.rdbuf(oldOut);
    std::cin.rdbuf(oldIn);
    const std::string told = out.text();
    const std::string after = homeState(w);
    check(atFirst == after, when, "when the first character is printed, home has not got all of it yet");
    std::string left;
    std::getline(keys, left);
    check(left == "1", when, "the return read from the keyboard");
    check(savedBefore || !std::ifstream("save.txt"), when, "the return saved the game");

    // 2. The graves: the sortie's, in the order they fell, behind the ones already there.
    const std::vector<DeathRecord> &graves = w.state.necropolis.records();
    bool gravesOk = graves.size() == gravesBefore + done.fallen.size();
    for (size_t i = 0; gravesOk && i < done.fallen.size(); ++i)
    {
        const DeathRecord &g = graves[gravesBefore + i], &f = done.fallen[i].record;
        gravesOk = g.name == f.name && g.floorDied == f.floorDied && g.turn == 7 && f.turn == 7 && g.cause == f.cause
                   && g.skills == f.skills;
    }
    check(gravesOk, when, "the graves are not the sortie's, in the order they fell, with its number");

    // The text, piece by piece and then whole.
    const std::string heading = "\n=== Sortie 7: Party 1, floor 3 ===\n\n";
    std::string fallenLines;
    for (const Fallen &f : done.fallen)
        fallenLines += f.record.name + "'s name is cut into the Necropolis.\n";
    const std::string closing = std::string(cleared ? "=== Floor taken ===\n" : "=== Floor held them ===\n")
                               + "Tower record: floor " + std::to_string(w.state.highestFloor)
                               + "  |  Essence: " + std::to_string(w.state.essence) + "\n";
    const Team &team = w.postings.barracks().at(w.party);
    // The line about wounds only if one of them is below their maximum (6c-4).
    bool woundedBack = false;
    for (int id : team.getMembersIds())
    {
        const Stats s = w.roster.findUnitById(id).getStats();
        woundedBack = woundedBack || s.getHealth() < s.getMaxHealth();
    }
    if (!team.getMembersIds().empty())
        ++(woundedBack ? c.backWounded : c.backWhole);
    const std::string back = team.getMembersIds().empty()
                                 ? NOBODY_BACK
                                 : (woundedBack ? COME_BACK : std::string())
                                       + captured([&] { team.printTeam(w.roster, {}); });

    check(told.compare(0, heading.size(), heading) == 0, when,
          "the return does not open with \"=== Sortie 7: Party 1, floor 3 ===\"");
    check(count(told, "=== Sortie") == 1, when, "the return has more than one heading");
    const size_t atChronicle = told.find(done.chronicle);
    check(atChronicle == heading.size(), when, "the chronicle does not follow the heading");
    size_t at = atChronicle == std::string::npos ? 0 : atChronicle + done.chronicle.size();
    for (const Fallen &f : done.fallen)
    {
        const std::string line = f.record.name + "'s name is cut into the Necropolis.\n";
        const size_t found = told.find(line, at);
        check(found != std::string::npos && count(told, line) == 1,
              when, "a fallen has no line, or not once, after the chronicle and the ones who fell before",
              ": " + f.record.name);
        if (found != std::string::npos)
            at = found + line.size();
    }
    check(count(told, "name is cut into the Necropolis.") == done.fallen.size(),
          when, "the lines \"... name is cut into the Necropolis.\" are not one per fallen of this sortie");
    const size_t atResult = told.find(cleared ? "=== Floor taken ===" : "=== Floor held them ===");
    check(atResult != std::string::npos && atResult >= at, when, "the result does not come after the fallen");
    check(told.size() >= back.size() && told.compare(told.size() - back.size(), back.size(), back) == 0,
          when, "those who came back, or the line for nobody, are not the end of it");
    check(count(told, NOBODY_BACK) == (team.getMembersIds().empty() ? 1u : 0u)
              && (team.getMembersIds().empty() ? told.find("They come back down") == std::string::npos : true),
          when, "\"No one came back to tell it.\" is not there exactly when nobody came back");
    // Only a floor taken pays, so only a floor taken with nobody back leaves anything up there.
    const bool stays = team.getMembersIds().empty() && cleared;
    check(count(told, STAYS) == (stays ? 1u : 0u), when,
          "\"What the floor paid them stays up there\" is not there exactly when the floor was taken and nobody came back");
    const std::string whole = heading + done.chronicle + "\n" + fallenLines + (fallenLines.empty() ? "" : "\n")
                              + closing + (stays ? STAYS : "") + back;
    if (told != whole)
    {
        size_t i = 0;
        while (i < told.size() && i < whole.size() && told[i] == whole[i])
            ++i;
        check(false, when, "the return is not what it should be",
              "; from character " + std::to_string(i) + ", \"" + withoutColour(told.substr(i, 60)) + "\" where \""
                  + withoutColour(whole.substr(i, 60)) + "\" was due");
    }

    ++c.returns;
    if (remembered)
        ++c.remembered;
    const size_t dead = done.fallen.size();
    if (dead == 0) ++c.none;
    if (dead == 1) ++c.one;
    if (dead >= 2) ++c.several;
    if (done.climbers.empty()) ++c.allFallen;
    if (cleared && done.climbers.empty())
    {
        ++c.takenByNobody;
        // 5. Taken with nobody back: the record comes, the floor's essence stays up there, and it is
        //    told after the names.
        check(w.state.highestFloor == 3 && done.essence >= 3 && w.state.essence == essenceBefore,
              when, "taken with nobody back, and the record did not arrive or the essence did");
    }
    if (cleared && !done.climbers.empty()) ++c.takenBack;
    if (!cleared && !done.climbers.empty()) ++c.heldBack;

    if (dumpReturn.empty() && dead >= 2 && !done.climbers.empty() && remembered)
    {
        dumpReturn = withoutColour(told);
        // The scout goes up from the same world, until the tower keeps them.
        for (unsigned s = 0; s < 200 && dumpNecropolis.empty(); ++s)
        {
            World again = w;
            bool lost = false;
            sendScout(again, s, lost);
            if (lost)
                dumpNecropolis = withoutColour(captured([&] { again.state.necropolis.print(); }));
        }
    }
}

// 6. A return whose sortie does not carry exactly its party throws, and leaves home as it was. Each case
//    breaks one sortie, played for real, that has somebody alive and somebody fallen.
static void refused(const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries, int &cases)
{
    for (unsigned seed = 0; seed < 50; ++seed)
    {
        World w(ObjectiveType::Hold, 260, seed, true);
        StepResult result = StepResult::Ongoing;
        for (int calls = 0; result == StepResult::Ongoing && calls < 100; ++calls)
            result = advanceSortie(w.state.sorties.at(0), w.team(), w.roster, w.state, encounters, injuries);
        const Sortie played = w.state.sorties.at(0);
        if (played.climbers.size() < 2 || played.fallen.empty())
            continue;
        w.state.sorties.clear();

        std::vector<std::pair<std::string, Sortie>> broken;
        Sortie s = played;
        s.climbers.clear();
        s.fallen.clear();
        broken.push_back({"a sortie that never entered", s});
        s = played;
        s.climbers.pop_back();
        broken.push_back({"a member missing", s});
        s = played;
        s.climbers.push_back(s.climbers.front());
        broken.push_back({"a member carried twice", s});
        s = played;
        s.fallen.push_back(Fallen{s.climbers.front().getId(), s.fallen.front().record});
        broken.push_back({"a member alive and fallen at once", s});
        s = played;
        s.climbers.push_back(w.roster.findUnitById(1)); // Home, in the Bench
        broken.push_back({"a climber who is not in the party", s});
        s = played;
        s.fallen.push_back(Fallen{1, s.fallen.front().record});
        broken.push_back({"a fallen who is not in the party", s});

        for (const std::pair<std::string, Sortie> &one : broken)
        {
            const std::string &what = one.first;
            const Sortie &sortie = one.second; // a lambda cannot capture a structured binding in C++17
            const std::string before = homeState(w);
            std::string error;
            const std::string said = captured([&] {
                try
                {
                    returnSortie(sortie, result == StepResult::Cleared, w.team(), w.roster, w.state);
                }
                catch (const std::runtime_error &e)
                {
                    error = e.what();
                }
            });
            const std::string when = "refused, seed " + std::to_string(seed) + ", " + what;
            check(!error.empty(), when, "the return did not throw std::runtime_error");
            check(said.empty(), when, "the refused return printed something");
            check(homeState(w) == before, when, "the refused return changed home");
            ++cases;
        }
        return; // one played sortie is enough: each case is the same rule broken a different way
    }
}

// 7. The wound line of a unit with no trait. Every climber has their traits taken away before entering.
static void bareWounds(const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries, int &bare)
{
    for (unsigned seed = 0; seed < 50; ++seed)
    {
        World w(ObjectiveType::Hold, 260, seed, false);
        for (int id : w.team().getMembersIds())
        {
            Unit &u = w.roster.findUnitById(id);
            const std::vector<std::string> traits = u.getSkills();
            for (const std::string &t : traits)
                u.removeSkill(t);
        }
        StepResult result = StepResult::Ongoing;
        for (int calls = 0; result == StepResult::Ongoing && calls < 100; ++calls)
            result = advanceSortie(w.state.sorties.at(0), w.team(), w.roster, w.state, encounters, injuries);
        std::istringstream lines(w.state.sorties.at(0).chronicle);
        std::string line;
        while (std::getline(lines, line))
        {
            const size_t at = line.find("is wounded.");
            if (at == std::string::npos)
                continue;
            ++bare;
            check(at > 0 && line[at - 1] == ' ', "bare, seed " + std::to_string(seed),
                  "a wound line has no space before \"is wounded.\"", ": \"" + line + "\"");
        }
    }
}

// 3. A scout's grave stores 0 and prints no number; a party's says which sortie.
static void scouts(int &lost, int &back)
{
    for (unsigned seed = 0; seed < 200; ++seed)
    {
        World w(ObjectiveType::Hold, 400, 0, true);
        w.state.sorties.clear();
        w.state.floorObjectives[3] = Objective{ObjectiveType::Hold, 400, 4}; // the floor the scout goes to
        bool isLost = false;
        const std::string said = sendScout(w, seed, isLost);
        const std::string when = "scout, seed " + std::to_string(seed);
        if (!isLost)
        {
            ++back;
            check(w.state.necropolis.records().size() == 1, when, "a scout who came back left a grave");
            continue;
        }
        ++lost;
        check(said.find("Home goes up to floor 3 and does not come back.") != std::string::npos,
              when, "the scout was lost without a word");
        const std::vector<DeathRecord> &graves = w.state.necropolis.records();
        check(graves.size() == 2 && graves.back().name == "Home" && graves.back().turn == 0,
              when, "the scout's grave does not store 0",
              " (it stores " + (graves.size() == 2 ? std::to_string(graves.back().turn) : std::string("nothing")) + ")");
        const std::string listing = captured([&] { w.state.necropolis.print(); });
        check(listing == "=== The Necropolis (2 fallen) ===\n"
                         "  Odile Marsh, Brave and Greedy - fell on floor 2 (sortie 6), taken by an accident too strange"
                         " to explain.\n"
                         "  Home - fell on floor 3, lost scouting the floor alone.\n",
              when, "the Necropolis with a party's grave and a scout's does not read as it should", ":\n" + listing);
    }
}

int main()
{
    const std::vector<Encounter> encounters = loadEncounters("resources/encounters.txt");
    const std::vector<Injury> injuries = loadInjuries("resources/injuries.txt");

    check(captured([] { Necropolis().print(); }) == EMPTY_NECROPOLIS, "", "the empty Necropolis is not the empty text",
          ": \"" + EMPTY_NECROPOLIS.substr(0, EMPTY_NECROPOLIS.size() - 1) + "\"");

    Counts c;
    const ObjectiveType types[] = {ObjectiveType::Slay, ObjectiveType::Hold, ObjectiveType::Retrieve,
                                   ObjectiveType::Rescue};
    for (ObjectiveType type : types)
        for (int difficulty : {120, 200, 260, 400})
            for (unsigned seed = 0; seed < 50; ++seed)
                oneReturn(type, difficulty, seed, seed % 2 == 1, false, encounters, injuries, c);
    for (ObjectiveType type : types)
        for (unsigned seed = 0; seed < 200; ++seed)
            oneReturn(type, 60, seed, seed % 2 == 1, true, encounters, injuries, c);

    int lost = 0, back = 0;
    scouts(lost, back);
    int refusals = 0;
    refused(encounters, injuries, refusals);
    int bare = 0;
    bareWounds(encounters, injuries, bare);

    std::ofstream("return_text_screens.txt") << dumpReturn << "\n== the Necropolis, a scout lost after it\n"
                                             << dumpNecropolis << "\n== the Necropolis, empty\n"
                                             << captured([] { Necropolis().print(); });

    std::cout << "  " << c.returns << " returns: " << c.none << " with nobody fallen, " << c.one << " with one, "
              << c.several << " with two or more, " << c.allFallen << " with all of them; " << c.takenBack
              << " taken and " << c.heldBack << " held with somebody back, " << c.takenByNobody
              << " taken with nobody back; " << c.remembered << " with a grave from before; " << c.backWounded
              << " back with somebody wounded and " << c.backWhole << " back whole" << std::endl;
    std::cout << "  " << c.fallenWhileEmpty << " steps with somebody fallen up there and nobody in the Necropolis"
              << std::endl;
    std::cout << "  scouts: " << lost << " lost, " << back << " back" << std::endl;
    std::cout << "  " << refusals << " returns that do not carry their party" << std::endl;
    std::cout << "  " << bare << " wound lines of units with no trait" << std::endl;
    check(c.none > 0, "", "no return with nobody fallen: the case is not reached");
    check(c.one > 0, "", "no return with one fallen: the case is not reached");
    check(c.several > 0, "", "no return with two or more fallen: the order of the lines is not tested");
    check(c.allFallen > 0, "", "no return with all of them fallen: the case is not reached");
    check(c.takenByNobody > 0, "", "no floor taken with nobody back: the case is not reached");
    check(c.takenBack > 0, "", "no floor taken with somebody back: the case is not reached");
    check(c.heldBack > 0, "", "no floor held with somebody back: the case is not reached");
    check(c.remembered > 0, "", "no return with a grave from before: the case is not reached");
    check(c.backWounded > 0, "", "no return with somebody back wounded: the case is not reached");
    check(c.backWhole > 0, "", "no return with everybody back whole: the case is not reached");
    check(c.fallenWhileEmpty > 0, "", "nobody fell up there with the Necropolis empty: the case is not reached");
    check(lost > 0, "", "no scout was lost: the case is not reached");
    check(bare > 0, "", "no unit with no trait was wounded: the case is not reached");
    check(refusals == 6, "", "the six ways of not carrying the party were not all tried");
    check(back > 0, "", "no scout came back: the case is not reached");
    check(!dumpReturn.empty() && !dumpNecropolis.empty(), "", "no screens to write: the case is not reached");

    if (failures > 0)
    {
        for (const auto &f : failedBy)
            std::cout << "  " << f.second << " x " << f.first << std::endl;
        std::cout << "FAIL (" << failures << ")" << std::endl;
        return 1;
    }
    std::cout << "PASS" << std::endl;
    return 0;
}
