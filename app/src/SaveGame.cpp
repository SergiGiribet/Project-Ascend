#include "SaveGame.h"
#include "Incursion.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <system_error>
#include <stdexcept>
#include <sstream>

// The version the game writes, and the line that closes every save of that version. A save is read
// from the top, so a cut always keeps its first line and loses its last: the version says whether the
// marker has to be there, and only a save that has it is whole. Saves from before the marker are
// version 1 -- every save the game ever wrote starts with "version 1" -- and they still load without
// it, as they always have: for those, a file that stops between two blocks cannot be told apart from
// one that is whole. Version 3 (6c-3a) adds the game clock: "clock" and "scale" at the top, and a
// sortie's "departed" is the game clock's from then on, no longer the computer's; each sortie's
// "estimate", in game minutes; and a [sortiereport] block after a sortie that left with a scout's word.
// Version 4 (6c-3b) adds each sortie's calendar: "played", the calls of advanceSortie made so far, and
// "result", what the last one came to. From version 4 the game saves sorties already on their floor.
// Version 5 (6c-4) adds "rested" at the top, after the clock: how far rest has been counted, in game
// seconds (GameState::rested).
static const int SAVE_VERSION = 5;
static const std::string END_MARKER = "[end]";

// A sortie's result as the save writes it, in words, and back.
static std::string resultName(StepResult result)
{
    switch (result)
    {
    case StepResult::Ongoing: return "ongoing";
    case StepResult::Cleared: return "cleared";
    case StepResult::Lost:    return "lost";
    }
    throw std::logic_error("resultName: a StepResult without a name");
}

static StepResult readResult(const std::string &value)
{
    if (value == "ongoing") return StepResult::Ongoing;
    if (value == "cleared") return StepResult::Cleared;
    if (value == "lost")    return StepResult::Lost;
    throw std::runtime_error("Save file has an unknown result: " + value);
}

// The version line, whole: "version 1" to "version 4" and nothing else. Throws std::runtime_error for
// any other line, naming it.
static int readVersion(const std::string &line)
{
    const std::string key = "version ";
    if (line.compare(0, key.size(), key) != 0)
        throw std::runtime_error("Save file does not start with its version: " + line);
    for (int v = 1; v <= SAVE_VERSION; ++v)
        if (line == key + std::to_string(v))
            return v;
    throw std::runtime_error("Save file has an unknown version: " + line.substr(key.size()));
}

// Whether a line other than the marker is the marker with blanks around it. The game never writes one,
// so it is refused like any other damage -- but as what it is, not as a marker that is missing.
static bool looksLikeEndMarker(const std::string &line)
{
    const std::string blanks = " \t\r";
    const size_t first = line.find_first_not_of(blanks);
    if (first == std::string::npos)
        return false;
    const size_t last = line.find_last_not_of(blanks);
    return line != END_MARKER && line.compare(first, last - first + 1, END_MARKER) == 0;
}

// A list on one line, comma separated, written only if there is anything to write -- an
// absent key means the default, and a unit with no traits simply has no skills line.
static void writeList(std::ofstream &out, const std::string &key,
                      const std::vector<std::string> &items)
{
    if (items.empty())
        return;

    out << key << " ";
    bool first = true;
    for (const std::string &item : items)
    {
        if (!first)
            out << ",";
        out << item;
        first = false;
    }
    out << "\n";
}

// The fields of one unit, in the order the save has always had them. Only the fields: the line that
// opens the block is the caller's, so a block of another name can hold a unit too.
static void writeUnit(std::ofstream &out, const Unit &u)
{
    const Stats s = u.getStats();
    out << "id " << u.getId() << "\n";
    out << "name " << u.getName() << "\n";
    out << "race " << u.getRace() << "\n";
    out << "level " << u.getLevel() << "\n";
    out << "xp " << u.getExperience() << "\n";
    out << "hp " << s.getHealth() << "\n";
    out << "maxHp " << s.getMaxHealth() << "\n";
    out << "str " << s.getStrength() << "\n";
    out << "con " << s.getConstitution() << "\n";
    out << "history " << u.getHistory() << "\n";

    if (!u.getHook().empty())
        out << "hook " << u.getHook() << "\n";

    writeList(out, "skills", u.getSkills());

    for (const Injury &inj : u.getInjuries())
        out << "injury " << inj.name << "," << inj.strPenalty << "," << inj.conPenalty << "\n";
}

// The fields of one scout's report, with the same rule as writeUnit: a [report] says first which floor
// it is about, a [sortiereport] belongs to the sortie before it.
static void writeReport(std::ofstream &out, const Report &r)
{
    if (!r.scout.empty())
        out << "scout " << r.scout << "\n";
    out << "scoutId " << r.scoutId << "\n";
    out << "sawObjective " << (r.sawObjective ? 1 : 0) << "\n";
    out << "sawDanger " << (r.sawDanger ? 1 : 0) << "\n";
    out << "bias " << r.bias << "\n";
    out << "claimedType " << static_cast<int>(r.claimed.type) << "\n";
    out << "claimedDifficulty " << r.claimed.difficulty << "\n";
    out << "claimedRounds " << r.claimed.rounds << "\n";
}

// The fields of one death, with the same rule as writeUnit.
static void writeDeath(std::ofstream &out, const DeathRecord &d)
{
    out << "name " << d.name << "\n";
    out << "floor " << d.floorDied << "\n";
    out << "cause " << d.cause << "\n";
    out << "turn " << d.turn << "\n";
    writeList(out, "skills", d.skills);
}

void saveGame(const std::string &path, const GameState &state, const Roster &roster,
              const Barracks &barracks, const TrainingCamp &camp)
{
    // The save is written whole next to the old one, checked, and only then put in its place: until
    // that moment the old one is not touched, so a write cut short leaves it as it was. A .tmp left
    // behind by an earlier failure is simply written over.
    const std::string tmp = path + ".tmp";
    std::ofstream out(tmp, std::ios::out | std::ios::trunc);
    if (!out)
        throw std::runtime_error("Could not open save file: " + path);

    out << "version " << SAVE_VERSION << "\n";
    out << "essence " << state.essence << "\n";
    out << "lastSeen " << state.lastSeen << "\n";
    out << "clock " << state.clock << "\n";
    out << "rested " << state.rested << "\n";
    out << "scale " << state.scale << "\n";
    out << "highestFloor " << state.highestFloor << "\n";
    out << "incursionCount " << state.incursionCount << "\n";
    out << "nextUnitId " << state.nextUnitId << "\n";

    for (const Unit &u : roster.units())
    {
        out << "\n[unit]\n";
        writeUnit(out, u);
    }

    for (const DeathRecord &d : state.necropolis.records())
    {
        out << "\n[death]\n";
        writeDeath(out, d);
    }

    for (const auto &[n, obj] : state.floorObjectives)
    {
        out << "\n[floor]\n";
        out << "n " << n << "\n";
        out << "type " << static_cast<int>(obj.type) << "\n";
        out << "difficulty " << obj.difficulty << "\n";
        out << "rounds " << obj.rounds << "\n"; 
    }

    for (const auto &[n, r] : state.floorReports)
    {
        out << "\n[report]\n";
        out << "n " << n << "\n";
        writeReport(out, r);
    }


    // Last on purpose: a party is a list of ids, so every one of them has to be back on the
    // roster before the party that names them is read.
    for (int i = 0; i < barracks.count(); ++i)
    {
        const Team &t = barracks.at(i);
        out << "\n[party]\n";
        out << "name " << t.getName() << "\n";
        std::vector<std::string> ids;
        for (int id : t.getMembersIds())
            ids.push_back(std::to_string(id));
        writeList(out, "members", ids);
    }

    // The camp holds ids too, so like the parties it is written after the units. One line
    // per trainer: the first id is theirs, the rest are the trainees under them.
    out << "\n[camp]\n";
    out << "slots " << camp.purchasedSlots() << "\n";
    for (const TrainingCamp::Assignment &a : camp.assignments())
    {
        std::vector<std::string> ids;
        ids.push_back(std::to_string(a.trainerId));
        for (int id : a.traineeIds)
            ids.push_back(std::to_string(id));
        writeList(out, "trainer", ids);
    }

    // Last of all. A sortie names a party by INDEX, so every [party] block has to have been read and
    // turned into a real party before this one means anything. Each is followed by the party it
    // carries, if it carries one yet: a [climber] per member alive up there, then a [fallen] per
    // member dead, in the order they fell. A sortie that does not carry it yet writes exactly what it
    // did before there was anything to carry, essence included: none.
    for (const Sortie &s : state.sorties)
    {
        out << "\n[sortie]\n";
        out << "number " << s.number << "\n";
        out << "party " << s.partyIndex << "\n";
        out << "floor " << s.floor << "\n";
        out << "departed " << s.leftAt << "\n";
        out << "estimate " << s.estimate << "\n";
        out << "played " << s.played << "\n";
        out << "result " << resultName(s.result) << "\n";
        out << "seed " << s.seed << "\n";
        if (carriesParty(s))
            out << "essence " << s.essence << "\n";

        if (s.fs)
        {
            const FloorState &fs = *s.fs;

            std::visit(overloaded{
                [&](const HoldState &h)
                {
                    out << "mission hold\n";
                    out << "round " << h.round << "\n";
                    out << "failures " << h.failures << "\n";
                },
                [&](const SlayState &sl)
                {
                    out << "mission slay\n";
                    out << "enemyHp " << sl.enemyHp << "\n";
                    out << "failures " << sl.failures << "\n";
                },
                [&](const RetrieveState &rt)
                {
                    out << "mission retrieve\n";
                    out << "passes " << rt.passes << "\n";
                    out << "exposure " << rt.exposure << "\n";
                    out << "extra " << rt.extra << "\n";
                    out << "found " << (rt.found ? 1 : 0) << "\n";
                },
                [&](const RescueState &rs)
                {
                    out << "mission rescue\n";
                    out << "round " << rs.round << "\n";
                    out << "progress " << rs.progress << "\n";
                },
            }, fs.mission);

            out << "cause " << fs.cause << "\n";
            out << "traitMod " << fs.traitMod << "\n";
            out << "lastLine " << fs.lastLine << "\n";
            out << "rng " << s.rng << "\n";
        }

        // One "chronicle" line per line of text, in order, and none if there is no text. A blank
        // line is the key on its own, with no space after it, so an editor that trims trailing
        // spaces cannot make it disappear.
        std::istringstream text(s.chronicle);
        std::string textLine;
        while (std::getline(text, textLine))
        {
            out << "chronicle";
            if (!textLine.empty())
                out << " " << textLine;
            out << "\n";
        }

        // What the scout had said as they left, if anyone had: after the sortie's own lines and before
        // the party it carries, so that it is read into the right sortie as the [climber]s are.
        if (s.report)
        {
            out << "\n[sortiereport]\n";
            writeReport(out, *s.report);
        }

        for (const Unit &u : s.climbers)
        {
            out << "\n[climber]\n";
            writeUnit(out, u);
        }

        // The grave as it was dug, and whose it is: that unit is still on the roster until the party is
        // back, and the record alone does not say which one it was.
        for (const Fallen &f : s.fallen)
        {
            out << "\n[fallen]\n";
            out << "id " << f.unitId << "\n";
            writeDeath(out, f.record);
        }
    }

    // After everything, so that it is there only if everything before it is.
    out << "\n" << END_MARKER << "\n";

    // Closing flushes what is still buffered, and that is where a full disk usually shows: only the
    // state after close() says whether every byte reached the file.
    out.close();
    std::error_code error;
    if (out.fail())
    {
        // Ours, and half written: tidied away if it can be, and left for the next save to write over
        // if it cannot. Not worth a second error.
        std::filesystem::remove(tmp, error);
        throw std::runtime_error("Could not write save file: " + path);
    }

    // std::filesystem::rename and not std::rename: the C one fails on Windows when the target exists,
    // which it always does after the first save, while this one replaces it on every platform (on
    // POSIX it is rename(2), on Windows MoveFileEx with MOVEFILE_REPLACE_EXISTING). The error_code
    // overload so that a failure is told like every other one here.
    std::filesystem::rename(tmp, path, error);
    if (error)
    {
        std::filesystem::remove(tmp, error);
        throw std::runtime_error("Could not replace save file: " + path);
    }
}

bool SaveWarning::failed(Clock::time_point now)
{
    if (lastTold_ && now - *lastTold_ < REMIND_EVERY)
        return false;
    lastTold_ = now;
    return true;
}

void SaveWarning::succeeded()
{
    lastTold_.reset();
}

bool saveOrWarn(const std::string &path, const GameState &state, const Roster &roster,
                const Barracks &barracks, const TrainingCamp &camp, SaveWarning &warning,
                SaveWarning::Clock::time_point now)
{
    try
    {
        saveGame(path, state, roster, barracks, camp);
        warning.succeeded();
        return true;
    }
    catch (const std::runtime_error &)
    {
        // A full disk is the player's to deal with, but locking them out of the game would do more
        // harm than good. What failed is not told: the player can do nothing with it.
        if (warning.failed(now))
            std::cout << "Progress could not be saved. Anything saved before is untouched." << std::endl;
        return false;
    }
}

// The fields of the unit currently being read. They arrive one per line, and the Unit itself
// cannot be built until the last of them has: the constructor wants the id, and the stats want
// four numbers that come on four different lines.
struct PendingUnit
{
    int id = 0, race = 1, level = 1, xp = 0;
    int hp = 100, maxHp = 100, str = 10, con = 10;
    std::string name, history, hook;
    std::vector<std::string> skills;
    std::vector<Injury> injuries;
};

struct PendingDeath
{
    std::string name, cause;
    int floor = 0, turn = 0;
    std::vector<std::string> skills;
};

// A [fallen] block: a death, and the id of the unit it belongs to.
struct PendingFallen
{
    int id = 0;
    bool hasId = false;     // without an id the grave belongs to nobody on the roster: refused
    PendingDeath death;
};

// A party is read as a name and a list of ids, and only turned into a real one once the
// whole block has arrived -- Barracks::assign wants the roster to already hold each member.
// One trainer and the trainees under them, held until the block ends: the camp validates
// every id against the roster, and slots have to be bought before a trainer can take one.
struct PendingCamp
{
    int slots = TrainingCamp::STARTING_SLOTS;
    std::vector<std::vector<int>> trainers; // each: the trainer id, then their trainees
};

struct PendingParty
{
    std::string name;
    std::vector<int> members;
};

struct PendingFloor
{
    int n = 0, type = 0, difficulty = 0, rounds = 0;
};

struct PendingReport
{
    int n = 0, scoutId = -1, bias = 0, claimedType = 0, claimedDifficulty = 0, claimedRounds = 0;
    std::string scout;
    bool sawObjective = false, sawDanger = false;
};

static ObjectiveType toType(int t)
{
    if (t < 0 || t > 3)
        throw std::runtime_error("Save file has an unknown objective type: " + std::to_string(t));
    return static_cast<ObjectiveType>(t);
}

// Takes one line of a unit's block, already split. A key it does not know is ignored; a number that
// is not one throws, as std::stoi does.
static void readUnitField(PendingUnit &p, const std::string &key, const std::string &value)
{
    if (key == "id")            p.id = std::stoi(value);
    else if (key == "race")     p.race = std::stoi(value);
    else if (key == "level")    p.level = std::stoi(value);
    else if (key == "xp")       p.xp = std::stoi(value);
    else if (key == "hp")       p.hp = std::stoi(value);
    else if (key == "maxHp")    p.maxHp = std::stoi(value);
    else if (key == "str")      p.str = std::stoi(value);
    else if (key == "con")      p.con = std::stoi(value);
    else if (key == "name")     p.name = value;
    else if (key == "history")  p.history = value;
    else if (key == "hook")     p.hook = value;
    else if (key == "skills")
    {
        std::istringstream ss(value);
        std::string item;
        while (std::getline(ss, item, ','))
            p.skills.push_back(item);
    }
    else if (key == "injury")
    {
        std::istringstream ss(value);
        std::string name, sp, cp;
        if (std::getline(ss, name, ',') && std::getline(ss, sp, ',') && std::getline(ss, cp))
            p.injuries.push_back(Injury{name, std::stoi(sp), std::stoi(cp)});
    }
}

// One line of a death's block, with the same rules as readUnitField.
static void readDeathField(PendingDeath &p, const std::string &key, const std::string &value)
{
    if (key == "name")          p.name = value;
    else if (key == "cause")    p.cause = value;
    else if (key == "floor")    p.floor = std::stoi(value);
    else if (key == "turn")     p.turn = std::stoi(value);
    else if (key == "skills")
    {
        std::istringstream ss(value);
        std::string item;
        while (std::getline(ss, item, ','))
            p.skills.push_back(item);
    }
}

// A unit's health is between 1 and its maximum, in every version (6c-4): the game never wrote anything
// else -- the dead leave the roster, or the copies up there, as they fall, and a knock at the camp
// stops at 1 -- and with health above the maximum the cap of rest would take it away without a word.
static Unit buildUnit(const PendingUnit &p)
{
    if (p.hp < 1 || p.hp > p.maxHp)
        throw std::runtime_error("Save file has unit " + std::to_string(p.id) + " with hp " + std::to_string(p.hp)
                                 + " of maxHp " + std::to_string(p.maxHp));
    Unit u(p.id);
    u.setName(p.name);
    u.setRace(p.race);
    u.setLevel(p.level);
    u.setExperience(p.xp);
    u.setStats(Stats(p.hp, p.maxHp, p.str, p.con));
    u.setHistory(p.history);
    u.setHook(p.hook);
    for (const std::string &t : p.skills)
        u.addSkill(t);
    for (const Injury &inj : p.injuries)
        u.addInjury(inj);
    return u;
}

static DeathRecord buildDeath(const PendingDeath &p)
{
    return DeathRecord{p.name, p.floor, p.cause, p.turn, p.skills};
}

static Report buildReport(const PendingReport &p)
{
    Report r;
    r.scout = p.scout;
    r.scoutId = p.scoutId;
    r.sawObjective = p.sawObjective;
    r.sawDanger = p.sawDanger;
    r.bias = p.bias;
    r.claimed = Objective{toType(p.claimedType), p.claimedDifficulty, p.claimedRounds};
    return r;
}

// A sortie that carries its party has to carry exactly that party: every member of it once, as a
// [climber] or as a [fallen], and nobody else. Anything else would write a unit back twice, bury one
// who stays alive at home, bring home one who never went or leave one up there for good -- so the
// save is refused instead of guessed at, each way with its own message. And it carries it exactly when
// it is on its floor: the copy is taken as they enter, so a sortie on its floor with no party to it has
// lost its party, and one with a party but no floor was never written by the game. A sortie sent and
// not entered carries nothing, and has nothing else to check. It runs once every block is in, so the
// order the [climber] and [fallen] blocks were written in does not matter.
static void checkCarriedParty(const Sortie &sortie, const Roster &roster, const Barracks &barracks)
{
    if (sortie.fs && !carriesParty(sortie))
        throw std::runtime_error("Save file has sortie " + std::to_string(sortie.number)
                                 + " on its floor, but no [climber] or [fallen] block for its party");
    if (!sortie.fs && carriesParty(sortie))
        throw std::runtime_error("Save file has [climber] or [fallen] blocks for sortie "
                                 + std::to_string(sortie.number) + ", which is not on its floor yet");
    if (!carriesParty(sortie))
        return;
    const std::string where = " in sortie " + std::to_string(sortie.number);
    auto climbersWith = [&](int id)
    {
        return std::count_if(sortie.climbers.begin(), sortie.climbers.end(),
                             [id](const Unit &u) { return u.getId() == id; });
    };
    auto fallenWith = [&](int id)
    {
        return std::count_if(sortie.fallen.begin(), sortie.fallen.end(),
                             [id](const Fallen &f) { return f.unitId == id; });
    };
    static const std::vector<int> nobody;
    const std::vector<int> &members = sortie.partyIndex >= 0 && sortie.partyIndex < barracks.count()
                                          ? barracks.at(sortie.partyIndex).getMembersIds()
                                          : nobody;
    // Every member is on the roster (a party only takes units that are), so a unit that is not is
    // not in the party either -- but that is the plainer thing to say about it.
    auto oneOfTheParty = [&](int id, const std::string &block)
    {
        if (!roster.contains(id))
            throw std::runtime_error("Save file has a [" + block + "] block for a unit not on the roster: "
                                     + std::to_string(id));
        if (std::find(members.begin(), members.end(), id) == members.end())
            throw std::runtime_error("Save file has a [" + block + "] block for unit " + std::to_string(id)
                                     + ", who is not in the sortie's party" + where);
    };

    for (const Unit &u : sortie.climbers)
    {
        oneOfTheParty(u.getId(), "climber");
        if (climbersWith(u.getId()) > 1)
            throw std::runtime_error("Save file has two [climber] blocks for unit "
                                     + std::to_string(u.getId()) + where);
    }
    for (const Fallen &f : sortie.fallen)
    {
        oneOfTheParty(f.unitId, "fallen");
        if (fallenWith(f.unitId) > 1)
            throw std::runtime_error("Save file has two [fallen] blocks for unit "
                                     + std::to_string(f.unitId) + where);
        if (climbersWith(f.unitId) > 0)
            throw std::runtime_error("Save file has unit " + std::to_string(f.unitId)
                                     + " as both a [climber] and a [fallen]" + where);
    }
    for (int id : members)
        if (climbersWith(id) + fallenWith(id) == 0)
            throw std::runtime_error("Save file has no [climber] or [fallen] block for unit "
                                     + std::to_string(id) + " of the sortie's party" + where);
}

// A party is in the tower at most once: main sends none that partyIsAway, catchUp takes every sortie
// of a party off the list together, and disbandParty shifts the indices of the others without ever
// making two meet. Two sorties naming one party would bring the same units home twice, so the save
// is refused. The party is named as the save writes it, by its index.
static void checkOneSortiePerParty(const std::vector<Sortie> &sorties)
{
    for (size_t i = 0; i < sorties.size(); ++i)
        for (size_t j = i + 1; j < sorties.size(); ++j)
            if (sorties[i].partyIndex == sorties[j].partyIndex)
                throw std::runtime_error("Save file has two sorties for party "
                                         + std::to_string(sorties[i].partyIndex) + ": sortie "
                                         + std::to_string(sorties[i].number) + " and sortie "
                                         + std::to_string(sorties[j].number));
}

// The game clock (6c-3a). A version 3 save has to say what it is and how fast it runs: without them
// every sortie's departure means nothing. A save from before it never wrote either, and is refused with
// one -- the game never wrote such a thing, and what it would mean is not guessed at; it is given the
// clock it was played on instead. Before version 3, every time was the computer's, at scale 1 -- that is
// how the game was played, and it must not speed up now -- so the clock is the last computer time the
// game had seen: lastSeen, or a departure after it, as one sortie sent after the last catchUp has.
// From there on it moves like any other, and every sortie is due at the moment it was due before.
// A version 3 save has to say, too, the last computer time the game saw and when each sortie left
// (QA, #23). The clock moves by the real time since lastSeen, so without it -- or with 0, which no game
// writes: a new game sets it as it starts -- the first look would count every second since 1970 as gone
// by, and every sortie would be back at once; and a sortie without its departure would have left at
// second 0. Before version 3 neither is refused: a save from before 6a has no lastSeen and could have
// no sortie out, and one with lastSeen 0 gets the latest departure as its clock, below.
// Then, for every version: the scale has to be one the game can run at, the clock cannot be before
// 0, and no sortie can have left after it, or before it began.
static void checkClock(int version, bool hasClock, bool hasScale, bool hasLastSeen,
                       const std::vector<bool> &hasDeparted, GameState &state)
{
    const std::string named = "Save file is version " + std::to_string(version) + " and has ";
    if (version >= 3)
    {
        if (!hasClock)
            throw std::runtime_error("Save file has no clock");
        if (!hasScale)
            throw std::runtime_error("Save file has no scale");
        if (!hasLastSeen)
            throw std::runtime_error("Save file has no lastSeen");
        if (state.lastSeen <= 0)
            throw std::runtime_error("Save file has a lastSeen of " + std::to_string(state.lastSeen)
                                     + ", before any time the game can have seen");
        for (size_t i = 0; i < state.sorties.size(); ++i)
            if (!hasDeparted[i])
                throw std::runtime_error("Save file has sortie " + std::to_string(state.sorties[i].number)
                                         + " without its departure");
    }
    else
    {
        if (hasClock)
            throw std::runtime_error(named + "a clock");
        if (hasScale)
            throw std::runtime_error(named + "a scale");
        state.scale = 1;
        state.clock = state.lastSeen;
        for (const Sortie &s : state.sorties)
            state.clock = std::max(state.clock, s.leftAt);
        state.lastSeen = state.clock;
    }

    if (state.scale < GameState::MIN_SCALE || state.scale > GameState::MAX_SCALE)
        throw std::runtime_error("Save file has a scale out of range: " + std::to_string(state.scale));
    if (state.clock < 0)
        throw std::runtime_error("Save file has a clock before 0: " + std::to_string(state.clock));
    for (const Sortie &s : state.sorties)
        if (s.leftAt < 0 || s.leftAt > state.clock)
            throw std::runtime_error("Save file has sortie " + std::to_string(s.number)
                                     + " leaving at " + std::to_string(s.leftAt)
                                     + ", outside the clock: " + std::to_string(state.clock));
}

// What each sortie was expected to take (6c-3a). A version 3 save has it for every sortie, and it is
// above 0: the march up and down alone is an hour, and the game never wrote less (6c-3b). Before
// version 3 there was none, and is refused with one; such a sortie was told by the formula it left
// under, sortieMinutes -- which is what it gets.
static void checkEstimates(int version, const std::vector<bool> &hasEstimate, std::vector<Sortie> &sorties)
{
    for (size_t i = 0; i < sorties.size(); ++i)
    {
        Sortie &s = sorties[i];
        const std::string which = "sortie " + std::to_string(s.number);
        if (version < 3)
        {
            if (hasEstimate[i])
                throw std::runtime_error("Save file is version " + std::to_string(version)
                                         + " and has an estimate for " + which);
            s.estimate = sortieMinutes(s.floor);
        }
        else if (!hasEstimate[i])
            throw std::runtime_error("Save file has " + which + " without its estimate");
        else if (s.estimate <= 0)
            throw std::runtime_error("Save file has " + which + " with an estimate that is not above 0: "
                                     + std::to_string(s.estimate));
    }
}

// Where a sortie stands in its calendar has to be one the game can reach (6c-3b): a Hold's round is
// its played calls, a Retrieve's passes one fewer, essence only on a floor taken, and so on. A save that says otherwise would play on
// from a floor no sortie was ever on, or come back at a time no step ended at.
static void checkMission(const Sortie &s, const GameState &state)
{
    const std::string which = "Save file has sortie " + std::to_string(s.number) + " with played "
                              + std::to_string(s.played);
    if (s.played < 0)
        throw std::runtime_error(which + ", below 0");
    if ((s.played > 0) != s.fs.has_value())
        throw std::runtime_error(which + (s.fs ? " and a floor state" : " and no floor state"));
    if (s.result != StepResult::Ongoing && s.played < 2)
        throw std::runtime_error(which + ", over before a step was played");
    // A floor pays only in the call that takes it (the floor's essence, a Retrieve's extra just
    // before): essence on a floor going, lost or not yet entered is a save no game wrote (QA, #27).
    if (s.essence > 0 && s.result != StepResult::Cleared)
        throw std::runtime_error(which + " and " + std::to_string(s.essence) + " essence, on a floor "
                                 + (s.result == StepResult::Lost ? "lost" : "not taken yet"));
    if (!s.fs)
        return;

    auto objective = state.floorObjectives.find(s.floor);
    if (objective == state.floorObjectives.end())
        throw std::runtime_error(which + " on floor " + std::to_string(s.floor) + ", which has no objective");
    const Objective &o = objective->second;
    const bool going = s.result == StepResult::Ongoing;
    const bool lost = s.result == StepResult::Lost;
    const int steps = s.played - 1;

    // Hold and Rescue count rounds the same way: the round about to be fought is the played calls,
    // unless the floor took the last of them mid-round, which ends it before the count moves on.
    auto rounds = [&](int round, const std::string &mission) {
        const bool counted = round == s.played && s.played <= o.rounds + (going ? 0 : 1);
        const bool wipedMidRound = lost && round == s.played - 1 && round <= o.rounds;
        if (!counted && !wipedMidRound)
            throw std::runtime_error(which + " and round " + std::to_string(round) + ", which its " + mission
                                     + " of " + std::to_string(o.rounds) + " rounds cannot reach "
                                     + (going ? "still going" : "over"));
    };
    std::visit(overloaded{
        [&](const HoldState &h)
        {
            if (o.type != ObjectiveType::Hold)
                throw std::runtime_error(which + " and a Hold on a floor that is not one");
            rounds(h.round, "Hold");
            if (s.result == StepResult::Cleared && h.round != o.rounds + 1)
                throw std::runtime_error(which + ", a Hold taken before its last round");
            if (h.failures < 0 || h.failures > steps)
                throw std::runtime_error(which + " and " + std::to_string(h.failures) + " rounds lost");
        },
        [&](const SlayState &sl)
        {
            if (o.type != ObjectiveType::Slay)
                throw std::runtime_error(which + " and a Slay on a floor that is not one");
            if (sl.failures < 0 || sl.failures > steps)
                throw std::runtime_error(which + " and " + std::to_string(sl.failures) + " counters taken");
            if (going && sl.enemyHp <= 0)
                throw std::runtime_error(which + ", still going against something already down");
        },
        [&](const RetrieveState &rt)
        {
            if (o.type != ObjectiveType::Retrieve)
                throw std::runtime_error(which + " and a Retrieve on a floor that is not one");
            if (rt.passes != steps)
                throw std::runtime_error(which + " and " + std::to_string(rt.passes) + " passes");
            if (rt.exposure < 0 || rt.extra < 0)
                throw std::runtime_error(which + " and a Retrieve below 0");
        },
        [&](const RescueState &rs)
        {
            if (o.type != ObjectiveType::Rescue)
                throw std::runtime_error(which + " and a Rescue on a floor that is not one");
            rounds(rs.round, "Rescue");
            if (rs.progress < 0)
                throw std::runtime_error(which + " and a Rescue's progress below 0");
        },
    }, s.fs->mission);
}

// Each sortie's calendar (6c-3b). A version 4 save has played and result for every sortie, and they fit
// its floor (checkMission). Before version 4 there were neither, and a save with either is refused;
// nor did the game ever write a sortie already on its floor -- catchUp played a sortie out in one go,
// on a copy -- so one is refused too, and the rest are at the door: played 0, going.
static void checkCalendar(int version, const std::vector<bool> &hasPlayed, const std::vector<bool> &hasResult,
                          GameState &state)
{
    for (size_t i = 0; i < state.sorties.size(); ++i)
    {
        Sortie &s = state.sorties[i];
        const std::string which = "sortie " + std::to_string(s.number);
        if (version < 4)
        {
            const std::string named = "Save file is version " + std::to_string(version) + " and has ";
            if (hasPlayed[i])
                throw std::runtime_error(named + "a played count for " + which);
            if (hasResult[i])
                throw std::runtime_error(named + "a result for " + which);
            if (s.fs)
                throw std::runtime_error(named + which + " already on its floor, which no game of that "
                                         "version wrote");
            s.played = 0;
            s.result = StepResult::Ongoing;
            continue;
        }
        if (!hasPlayed[i])
            throw std::runtime_error("Save file has " + which + " without its played count");
        if (!hasResult[i])
            throw std::runtime_error("Save file has " + which + " without its result");
        checkMission(s, state);
    }
}

// Where rest was counted to (6c-4). A version 5 save has to say it, and a save from before has to not:
// the loader ignores keys it does not know, so without this one would be taken in silence. Before
// version 5 it is the nearest event still pending, and never later than the clock: the return of a
// sortie over, the next call owed by one going (QA, debate 6c-4). Rest cannot have passed an event, or
// the first catchUp could not rest up to it. In a version 4 save every catchUp left every event after
// its clock, so this falls between the last catchUp and the clock -- time the units at home spent at
// home -- and gives no rest the game did not count. Before version 4 the calls were not timed: a sortie
// out for more than its march when the game last looked owes its first call before that look, and
// rest is counted from that call -- at most the time since it, which the rest of those builds healed in
// full at the first return anyway. Then, for every version: not before 0, not after the clock, and not
// after an event still pending. At the event is allowed: resting to where rest already is does nothing.
static void checkRested(int version, bool hasRested, GameState &state)
{
    if (version >= 5 && !hasRested)
        throw std::runtime_error("Save file has no rested");
    if (version < 5)
    {
        if (hasRested)
            throw std::runtime_error("Save file is version " + std::to_string(version) + " and has rested");
        state.rested = state.clock;
        for (const Sortie &s : state.sorties)
            state.rested = std::min(state.rested, s.result == StepResult::Ongoing ? nextCallAt(s) : returnAt(s));
    }

    if (state.rested < 0)
        throw std::runtime_error("Save file has rested before 0: " + std::to_string(state.rested));
    if (state.rested > state.clock)
        throw std::runtime_error("Save file has rested after the clock: " + std::to_string(state.rested)
                                 + ", clock " + std::to_string(state.clock));
    for (const Sortie &s : state.sorties)
    {
        const bool going = s.result == StepResult::Ongoing;
        const long long event = going ? nextCallAt(s) : returnAt(s);
        if (event < state.rested)
            throw std::runtime_error("Save file has sortie " + std::to_string(s.number)
                                     + (going ? " owed a call at " : " back at ") + std::to_string(event)
                                     + ", before rested: " + std::to_string(state.rested));
    }
}

bool loadGame(const std::string &path, GameState &state, Roster &roster,
              Barracks &barracks, TrainingCamp &camp)
{
    // Only a save that is not there is a first run. One that is there and cannot be read -- no
    // permission, a folder by that name, a lock held by another program -- refuses to load like a
    // damaged one: taken for a first run, the save at the end of the first round would replace it.
    std::error_code ec;
    const std::filesystem::file_status status = std::filesystem::status(path, ec);
    if (status.type() == std::filesystem::file_type::not_found)
        return false;
    if (ec)
        throw std::runtime_error("Save file cannot be checked: " + path + ": " + ec.message());
    if (!std::filesystem::is_regular_file(status))
        throw std::runtime_error("Save file is not a regular file: " + path);
    std::ifstream in(path);
    if (!in)
        throw std::runtime_error("Save file cannot be opened: " + path);

    PendingUnit pending;   // a [unit], or a [climber]: the same fields
    PendingDeath dying;
    PendingFallen falling;
    PendingCamp onCamp;
    PendingParty onParty;
    PendingFloor onFloor;
    PendingReport onReport;
    Sortie onSortie;   // no Pending twin: every field of a Sortie has a usable default, so
                       // unlike a Unit it can be filled in a line at a time -- with one rule for
                       // the floor state: its block opens with the "mission" line, which creates
                       // fs and picks the alternative every field after it is written into.
    bool onSortieEstimate = false;     // whether onSortie had an "estimate" line
    std::vector<bool> hasEstimate;     // the same for each sortie read, in state.sorties' order
    bool onSortieDeparted = false;     // and a "departed" line
    std::vector<bool> hasDeparted;
    bool onSortiePlayed = false;       // and a "played" line
    std::vector<bool> hasPlayed;
    bool onSortieResult = false;       // and a "result" line
    std::vector<bool> hasResult;
    std::string section;

    // The sortie a [climber] or [fallen] block belongs to: the last one read, which saveGame writes
    // right before them.
    auto lastSortie = [&]() -> Sortie &
    {
        if (state.sorties.empty())
            throw std::runtime_error("Save file has a [" + section + "] block before any [sortie]");
        return state.sorties.back();
    };

    auto closeSection = [&]()
    {
        if (section == "unit")
            roster.addUnit(buildUnit(pending));
        else if (section == "death")
            state.necropolis.addRecord(buildDeath(dying));
        else if (section == "floor")
            state.floorObjectives[onFloor.n] = Objective{toType(onFloor.type), onFloor.difficulty, onFloor.rounds};
        else if (section == "camp")
        {
            for (int i = TrainingCamp::STARTING_SLOTS; i < onCamp.slots; ++i)
                camp.buySlot();
            for (const std::vector<int> &line : onCamp.trainers)
            {
                if (line.empty() || !roster.contains(line[0]))
                    continue;
                camp.addTrainer(line[0], roster);
                for (size_t t = 1; t < line.size(); ++t)
                    if (roster.contains(line[t]))
                        camp.assignTrainee(line[0], line[t], roster);
            }
        }
        else if (section == "sortie")
        {
            state.sorties.push_back(onSortie);
            hasEstimate.push_back(onSortieEstimate);
            hasDeparted.push_back(onSortieDeparted);
            hasPlayed.push_back(onSortiePlayed);
            hasResult.push_back(onSortieResult);
        }
        else if (section == "climber")
            lastSortie().climbers.push_back(buildUnit(pending));
        else if (section == "fallen")
        {
            // returnSortie takes the unit off the roster by this id; without one the grave belongs
            // to nobody. Who the id names is checked with the rest of the party (checkCarriedParty).
            Sortie &sortie = lastSortie();
            if (!falling.hasId)
                throw std::runtime_error("Save file has a [fallen] block without an id");
            sortie.fallen.push_back(Fallen{falling.id, buildDeath(falling.death)});
        }
        else if (section == "party")
        {
            int index = barracks.create(onParty.name);
            for (int id : onParty.members)
                if (roster.contains(id))
                    barracks.assign(id, index, roster);
        }
        else if (section == "report")
            state.floorReports[onReport.n] = buildReport(onReport);
        else if (section == "sortiereport")
        {
            Sortie &sortie = lastSortie();
            if (sortie.report)
                throw std::runtime_error("Save file has two [sortiereport] blocks for sortie "
                                         + std::to_string(sortie.number));
            sortie.report = buildReport(onReport);
        }
        section.clear();
    };

    // 0 until the first line is read; that line has to be the version.
    int version = 0;
    bool hasClock = false, hasScale = false, hasLastSeen = false, hasRested = false;
    bool ended = false;
    bool firstLine = true;

    std::string line;
    while (std::getline(in, line))
    {
        // A CRLF line ending, as in a save written on Windows and copied here as it is: the "\r" is not
        // part of the line. Read in text mode, Windows takes it off itself; elsewhere it is left on.
        if (!line.empty() && line.back() == '\r')
            line.pop_back();

        // A UTF-8 byte order mark, as a Windows editor may put at the start of the file: not part of
        // the save. A version 1 save with one always loaded, because its version line went unread.
        if (firstLine)
        {
            firstLine = false;
            const std::string bom = "\xEF\xBB\xBF";
            if (line.compare(0, bom.size(), bom) == 0)
                line.erase(0, bom.size());
        }

        if (line.empty())
            continue;

        if (ended)
            throw std::runtime_error("Save file goes on after its end marker: " + line);

        if (version == 0)
        {
            version = readVersion(line);
            continue;
        }

        if (looksLikeEndMarker(line))
            throw std::runtime_error("Save file has a malformed end marker: \"" + line + "\"");

        if (line == END_MARKER)
        {
            if (version < 2)
                throw std::runtime_error("Save file is version 1 and has an end marker");
            closeSection();
            ended = true;
            continue;
        }

        if (line == "[unit]")
        {
            closeSection();
            section = "unit";
            pending = PendingUnit();
            continue;
        }

        if (line == "[death]")
        {
            closeSection();
            section = "death";
            dying = PendingDeath();
            continue;
        }

        if (line == "[floor]")
        {
            closeSection();
            section = "floor";
            onFloor = PendingFloor();
            continue;
        }

        if (line == "[camp]")
        {
            closeSection();
            section = "camp";
            onCamp = PendingCamp();
            continue;
        }

        if (line == "[sortie]")
        {
            closeSection();
            section = "sortie";
            onSortie = Sortie();
            onSortieEstimate = false;
            onSortieDeparted = false;
            onSortiePlayed = false;
            onSortieResult = false;
            continue;
        }

        if (line == "[climber]")
        {
            closeSection();
            section = "climber";
            pending = PendingUnit();
            continue;
        }

        if (line == "[fallen]")
        {
            closeSection();
            section = "fallen";
            falling = PendingFallen();
            continue;
        }

        if (line == "[party]")
        {
            closeSection();
            section = "party";
            onParty = PendingParty();
            continue;
        }

        if (line == "[report]")
        {
            closeSection();
            section = "report";
            onReport = PendingReport();
            continue;
        }

        if (line == "[sortiereport]")
        {
            if (version < 3)
                throw std::runtime_error("Save file is version " + std::to_string(version)
                                         + " and has a [sortiereport] block");
            closeSection();
            section = "sortiereport";
            onReport = PendingReport();
            continue;
        }

        size_t pos = line.find(' ');
        if (pos == std::string::npos)
        {
            // The one key that means something without a value: a blank line of the chronicle.
            if (section == "sortie" && line == "chronicle")
                onSortie.chronicle += "\n";
            continue;
        }
        std::string key = line.substr(0, pos);
        std::string value = line.substr(pos + 1);

        if (section.empty())
        {
            if (key == "essence")               state.essence = std::stoi(value);
            else if (key == "highestFloor")     state.highestFloor = std::stoi(value);
            else if (key == "incursionCount")   state.incursionCount = std::stoi(value);
            else if (key == "nextUnitId")       state.nextUnitId = std::stoi(value);
            else if (key == "lastSeen")
            {
                state.lastSeen = std::stoll(value);
                hasLastSeen = true;
            }
            else if (key == "clock")
            {
                state.clock = std::stoll(value);
                hasClock = true;
            }
            else if (key == "scale")
            {
                state.scale = std::stoi(value);
                hasScale = true;
            }
            else if (key == "rested")
            {
                state.rested = std::stoll(value);
                hasRested = true;
            }
            continue;
        }

        if (section == "unit")
        {
            readUnitField(pending, key, value);
        }

        if (section == "death")
        {
            readDeathField(dying, key, value);
            continue;
        }

        if (section == "climber")
        {
            readUnitField(pending, key, value);
            continue;
        }

        if (section == "fallen")
        {
            if (key == "id")
            {
                falling.id = std::stoi(value);
                falling.hasId = true;
            }
            else
                readDeathField(falling.death, key, value);
            continue;
        }

        if (section == "camp")
        {
            if (key == "slots")
                onCamp.slots = std::stoi(value);
            else if (key == "trainer")
            {
                std::vector<int> ids;
                std::istringstream ss(value);
                std::string item;
                while (std::getline(ss, item, ','))
                    ids.push_back(std::stoi(item));
                onCamp.trainers.push_back(ids);
            }
            continue;
        }

        if (section == "sortie")
        {
            // Everything a sortie has before its party is on the floor goes here, before the else
            // that takes any other key for floor state and throws if there is no floor yet.
            if (key == "number")            onSortie.number     = std::stoi(value);
            else if (key == "party")        onSortie.partyIndex = std::stoi(value);
            else if (key == "floor")        onSortie.floor      = std::stoi(value);
            else if (key == "departed")
            {
                onSortie.leftAt = std::stoll(value);
                onSortieDeparted = true;
            }
            else if (key == "estimate")
            {
                onSortie.estimate = std::stoi(value);
                onSortieEstimate = true;
            }
            else if (key == "played")
            {
                onSortie.played = std::stoi(value);
                onSortiePlayed = true;
            }
            else if (key == "result")
            {
                onSortie.result = readResult(value);
                onSortieResult = true;
            }
            else if (key == "seed")         onSortie.seed       = static_cast<unsigned int>(std::stoul(value));
            else if (key == "essence")      onSortie.essence    = std::stoi(value);
            else if (key == "chronicle")    onSortie.chronicle += value + "\n";
            else if (key == "mission")
            {
                onSortie.fs.emplace();
                if (value == "hold")            onSortie.fs->mission = HoldState{};
                else if (value == "slay")       onSortie.fs->mission = SlayState{};
                else if (value == "retrieve")   onSortie.fs->mission = RetrieveState{};
                else if (value == "rescue")     onSortie.fs->mission = RescueState{};
                else
                    throw std::runtime_error("Save file has an unknown mission: " + value);
            }
            else
            {
                if (!onSortie.fs)
                    throw std::runtime_error("Save file has floor state before its mission line: " + key);

                FloorState &fs = *onSortie.fs;
                if (key == "cause")             fs.cause = value;
                else if (key == "traitMod")     fs.traitMod = std::stoi(value);
                else if (key == "lastLine")     fs.lastLine = value;
                else if (key == "rng")
                {
                    std::istringstream ss(value);
                    if (!(ss >> onSortie.rng))
                        throw std::runtime_error("Save file has an unreadable rng state");
                }
                else
                    std::visit(overloaded{
                        [&](HoldState &h)
                        {
                            if (key == "round")         h.round = std::stoi(value);
                            else if (key == "failures") h.failures = std::stoi(value);
                        },
                        [&](SlayState &sl)
                        {
                            if (key == "enemyHp")       sl.enemyHp = std::stoi(value);
                            else if (key == "failures") sl.failures = std::stoi(value);
                        },
                        [&](RetrieveState &rt)
                        {
                            if (key == "passes")        rt.passes = std::stoi(value);
                            else if (key == "exposure") rt.exposure = std::stoi(value);
                            else if (key == "extra")    rt.extra = std::stoi(value);
                            else if (key == "found")    rt.found = (std::stoi(value) != 0);
                        },
                        [&](RescueState &rs)
                        {
                            if (key == "round")         rs.round = std::stoi(value);
                            else if (key == "progress") rs.progress = std::stoi(value);
                        },
                    }, fs.mission);
            }
            continue;
        }

        if (section == "party")
        {
            if (key == "name")
                onParty.name = value;
            else if (key == "members")
            {
                std::istringstream ss(value);
                std::string item;
                while (std::getline(ss, item, ','))
                    onParty.members.push_back(std::stoi(item));
            }
            continue;
        }

        if (section == "floor")
        {
            if (key == "n")                 onFloor.n = std::stoi(value);
            else if (key == "type")         onFloor.type = std::stoi(value);
            else if (key == "difficulty")   onFloor.difficulty = std::stoi(value);
            else if (key == "rounds")       onFloor.rounds = std::stoi(value);
            continue;
        }

        if (section == "report" || section == "sortiereport")
        {
            if (key == "n" && section == "report") onReport.n = std::stoi(value);
            else if (key == "scout")               onReport.scout = value;
            else if (key == "scoutId")             onReport.scoutId = std::stoi(value);
            else if (key == "sawObjective")        onReport.sawObjective = (std::stoi(value) != 0);
            else if (key == "sawDanger")           onReport.sawDanger = (std::stoi(value) != 0);
            else if (key == "bias")                onReport.bias = std::stoi(value);
            else if (key == "claimedType")         onReport.claimedType = std::stoi(value);
            else if (key == "claimedDifficulty")   onReport.claimedDifficulty = std::stoi(value);
            else if (key == "claimedRounds")       onReport.claimedRounds = std::stoi(value);
            continue;
        }

    }

    // The loop ends at the end of the file or at a read that failed; only the first is the end of the
    // save.
    if (in.bad())
        throw std::runtime_error("Save file could not be read to its end: " + path);

    // Before the last block is closed: a save cut inside it may not hold together either, and the cut
    // is what is wrong with it.
    if (version == 0)
        throw std::runtime_error("Save file is empty");
    if (version >= 2 && !ended)
        throw std::runtime_error("Save file ends before its end marker");

    closeSection();

    // Saves from before sorties carried their number: the counter only moved when a party came back,
    // so the ones still out take the numbers after it. That holds for every save such a build could
    // write, because none of them ever held a sortie already on its floor (whose entering would have
    // moved the counter too): catchUp takes a sortie out of state.sorties before playing it, and
    // resolveSortie plays a copy.
    for (Sortie &s : state.sorties)
        if (s.number == 0)
            s.number = ++state.incursionCount;

    checkClock(version, hasClock, hasScale, hasLastSeen, hasDeparted, state);
    checkEstimates(version, hasEstimate, state.sorties);
    checkCalendar(version, hasPlayed, hasResult, state);
    // Sorties from before the report was copied as they left: they get the floor's report as it is now,
    // which is what entering would have read before.
    if (version < 3)
        for (Sortie &s : state.sorties)
        {
            auto report = state.floorReports.find(s.floor);
            if (report != state.floorReports.end())
                s.report = report->second;
        }
    checkOneSortiePerParty(state.sorties);
    for (const Sortie &s : state.sorties)
        checkCarriedParty(s, roster, barracks);
    checkRested(version, hasRested, state);

    return true;
}