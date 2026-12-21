#include "src/Unit.h"
#include "src/Team.h"
#include "src/Necropolis.h"
#include "src/Roster.h"
#include "src/Generator.h"
#include "src/Incursion.h"
#include "src/Utils.h"
#include "src/GameState.h"
#include "src/Logger.h"
#include "src/Injury.h"
#include "src/TrainingCamp.h"
#include "src/Barracks.h"
#include "src/SaveGame.h"
#include "src/Sortie.h"
#include "src/Postings.h"

#include <iostream>
#include <ctime>

void printIntro()
{
    std::cout << std::endl;
    std::cout << "=== PROJECT ASCEND ===" << std::endl;
    std::cout << std::endl;
    std::cout << "The tower appeared without warning, and it has no top." << std::endl;
    std::cout << "Those who climb it do not come back. Yet the summoning" << std::endl;
    std::cout << "circle keeps offering souls -- each one with a name," << std::endl;
    std::cout << "a past, and a reason of their own to climb." << std::endl;
    std::cout << std::endl;
    std::cout << "Invoke them. Choose who ascends. Push higher, floor by" << std::endl;
    std::cout << "floor, and decide when courage becomes greed." << std::endl;
    std::cout << std::endl;
    std::cout << "When they die -- and they will -- they are gone for good." << std::endl;
    std::cout << "Only the Necropolis remembers. And sometimes, the newly" << std::endl;
    std::cout << "summoned arrive already carrying the echo of the fallen." << std::endl;
    std::cout << std::endl;
    std::cout << "How high will you climb on their shoulders?" << std::endl;
}

void Menu()
{
    std::cout << std::endl;
    std::cout << "=== PROJECT ASCEND ===" << std::endl;
    std::cout << "  1. Invoke a new unit" << std::endl;
    std::cout << "  2. Manage the parties" << std::endl;
    std::cout << "  3. Manage the training camp" << std::endl;
    std::cout << "  4. Enter the tower" << std::endl;
    std::cout << "  6. Visit the Necropolis" << std::endl;
    std::cout << "  8. View the roster" << std::endl;
    std::cout << "  9. Exit" << std::endl;
}

void TeamMenu()
{
    std::cout << std::endl;
    std::cout << "=== The Parties ===" << std::endl;
    std::cout << "  1. Assign a unit to a party" << std::endl;
    std::cout << "  2. Remove a unit from a party" << std::endl;
    std::cout << "  3. View the parties" << std::endl;
    std::cout << "  4. Form a new party" << std::endl;
    std::cout << "  5. Disband a party" << std::endl;
    std::cout << "  6. Return to main menu" << std::endl;
}

void TrainingCampMenu()
{
    std::cout << std::endl;
    std::cout << "=== Training Camp ===" << std::endl;
    std::cout << "  1. Assign a trainer" << std::endl;
    std::cout << "  2. Assign a trainee to a trainer" << std::endl;
    std::cout << "  3. Dismiss a trainer" << std::endl;
    std::cout << "  4. Dismiss a trainee" << std::endl;
    std::cout << "  5. Buy a trainer slot" << std::endl;
    std::cout << "  6. View the camp" << std::endl;
    std::cout << "  7. Return to menu" << std::endl;
}

void IncursionMenu()
{
    std::cout << std::endl;
    std::cout << "=== The Tower ===" << std::endl;
    std::cout << "  1. Send a party up a floor" << std::endl;
    std::cout << "  2. Send a scout to the next floor" << std::endl;
    std::cout << "  3. Return to main menu" << std::endl;
}

void ViewMenu()
{
    std::cout << std::endl;
    std::cout << "=== View Roster ===" << std::endl;
    std::cout << "  1. View Unit Details" << std::endl;
    std::cout << "  8. Return to main menu" << std::endl;
}

// Asks which party to act on. Returns its index, or -1 if the player backs out or names
// one that does not exist -- callers print nothing extra and simply do nothing.
int pickParty(const Barracks &barracks, const Roster &roster, const GameState &state)
{
    if (barracks.count() == 0)
    {
        std::cout << "No parties formed yet." << std::endl;
        return -1;
    }
    barracks.printAll(roster, awayUnitIds(state, barracks));
    std::cout << "Which party? (number, 0 to cancel)" << std::endl;
    int number = readChoice();
    if (number < 1 || number > barracks.count())
        return -1;
    return number - 1; // the player counts from one, the vector from zero
}

void printStatus(const GameState &state)
{
    std::cout << "Essence: " << COLOR_CYAN << state.essence << COLOR_RESET
              << "  |  Tower record: floor " << state.highestFloor << std::endl;
}

// Tells the player about every unit the save listed in a party and in the camp at once, and
// where each one ended up. Postings decided; this only says it, once, with their names.
static void narrateMoved(const std::vector<Postings::Moved> &moved, const Postings &postings,
                         const Roster &roster)
{
    for (const Postings::Moved &m : moved)
    {
        const std::string &who = roster.findUnitById(m.unitId).getName();
        const std::string &party = postings.barracks().at(m.partyIndex).getName();
        if (m.kept == Postings::Moved::Kept::Camp)
        {
            std::cout << who << " cannot be in two places. They stay at the training camp and leave "
                      << party << "." << std::endl;
        }
        else
        {
            std::cout << who << " is in the tower with " << party
                      << ", so they leave the training camp." << std::endl;
            for (int id : m.freedTrainees)
                std::cout << roster.findUnitById(id).getName()
                          << " is left without a trainer." << std::endl;
        }
    }
}

// Brings the world up to now and saves it before the player is asked anything: called at the start of
// every round of the main menu and of the tower submenu (Girquell, 2026-12-18), so a party that comes
// back while the player is in the tower is told there, whole, and is home there. catchUp tells each
// return as it lands -- heading, chronicle, graves, result, those who came back, the camp after it --
// and does nothing when nothing is due, so calling it again finds nothing more to do.
// The save is right after it, every time: a return plays out the same from its seed whenever it is
// played, but the camp tick after it draws on this session's rng, and closing the window before the
// save would let the player roll it again. Not only when something came back: catchUp always moves
// lastSeen, and once it plays steps (6c-3) it will change a sortie without bringing it home.
static void catchUpAndSave(Postings &postings, Roster &roster, GameState &state,
                           const std::vector<Encounter> &encounters, const std::vector<Injury> &injuries,
                           std::mt19937 &rng, SaveWarning &saveWarning)
{
    catchUp(postings, roster, state, encounters, injuries, rng, nowSeconds);
    saveOrWarn("save.txt", state, roster, postings.barracks(), postings.camp(), saveWarning);
}

static Postings loadPostings(GameState &state, Roster &roster, bool &returning,
                             std::vector<Postings::Moved> &moved)
{
    Barracks barracks;
    TrainingCamp camp;
    returning = loadGame("save.txt", state, roster, barracks, camp);
    // The scale: ASCEND_TIME_SCALE, if it is set, runs this run, but only a new game saves it; a
    // game that exists keeps its own, and the time it was closed goes by at that one. A bad one stops
    // the game here, like a bad save.
    applyTimeScale(state, timeScaleVariable(), returning, nowSeconds);
    // A new game's clock starts at 0, now: without this the first look at the clock would count every
    // second since 1970 as game time gone by.
    if (!returning)
        state.lastSeen = nowSeconds();
    Postings postings = Postings::fromSave(std::move(barracks), std::move(camp),
        state, moved);
    if (postings.barracks().count() == 0)
        postings.createParty("Party 1");
    return postings;
}

int main()
{
    enableConsoleColors();

    int choice = 0;
    try
    {
        std::tm tm = localTime(std::time(nullptr));
        char name[64];
        std::strftime(name, sizeof name, "sessions/session_%Y%m%d_%H%M%S.log", &tm);
        SessionLog log(name);

        Roster roster;
        GameState state;
        bool returning = false;
        std::vector<Postings::Moved> moved;
        Postings postings = loadPostings(state, roster, returning, moved);
        // Every save below goes through saveOrWarn with this, so that a save that fails warns and the
        // game goes on, and a lasting failure is not told every round.
        SaveWarning saveWarning;

        std::mt19937 rng(std::random_device{}());
        Generator gen("resources", rng);
        std::vector<Encounter> encounters = loadEncounters("resources/encounters.txt");
        std::vector<Injury> injuries = loadInjuries("resources/injuries.txt");

        // The intro is for whoever is arriving. Someone coming back already knows what the
        // tower is, and being told twice makes the save feel like it did not work.
        if (returning)
            std::cout << "The tower remembers where you left off." << std::endl;
        else
            printIntro();
        narrateMoved(moved, postings, roster);

        do
        {
            catchUpAndSave(postings, roster, state, encounters, injuries, rng, saveWarning);
            printSorties(state, postings.barracks());
            Menu();
            printStatus(state);

            choice = readChoice();

            switch (choice)
            {
            case 1:
            {
                std::cout << std::endl;
                int freeSlots = std::max(0, 5 - roster.size());

                std::cout << "The circle can be called three ways." << std::endl;
                for (int i = 0; i < static_cast<int>(SUMMON_TIERS.size()); i++) {
                    const SummonTier &t = SUMMON_TIERS[i];
                    int canPay = (i == 0 ? freeSlots : 0) + state.essence / t.price;
                    std::cout << "  " << (i + 1) << ". " << t.name << " -- " << t.price
                              << " essence (up to " << canPay << ")" << std::endl;
                }

                if (freeSlots > 0)
                    std::cout << "The first " << freeSlots
                              << " answer for nothing: the circle keeps offering while you are"
                              << " this few." << std::endl;

                std::cout << "Which? (0 to step away)" << std::endl;
                int pick = readChoice();
                if (pick < 1 || pick > static_cast<int>(SUMMON_TIERS.size()))
                    break;
                
                const SummonTier &tier = SUMMON_TIERS[pick - 1];

                int free = (pick == 1) ? freeSlots : 0;
                int affordable = free + state.essence / tier.price;

                if (affordable == 0)
                {
                    std::cout << "Not enough essence to invoke: " << state.essence
                              << "/" << tier.price << ". The circle stays dark." << std::endl;
                    break;
                }
                std::cout << "How many? (up to " << affordable << ", 0 to cancel)" << std::endl;
                int count = readChoice();
                if (count <= 0)
                    break;
                if (count > affordable)
                {
                    std::cout << "There is only essence enough for " << affordable << "." << std::endl;
                    count = affordable;
                }

                int freeUsed = std::min(count, free);
                int cost = (count - freeUsed) * tier.price;
                state.essence -= cost;

                if (cost > 0)
                    std::cout << "The circle drinks " << cost << " essence." << std::endl;
                else
                    std::cout << "The circle asks for nothing." << std::endl;
                std::cout << "The summoning circle glows..." << std::endl;

                for (int i = 0; i < count; ++i)
                {
                    Unit newUnit = gen.generateUnit(state.nextUnitId++, state.necropolis, tier);
                    roster.addUnit(newUnit);
                    newUnit.printUnit(false); // just summoned: at home
                }
                break;
            }
            case 2:
            {
                do
                {
                    TeamMenu();
                    choice = readChoice();

                    switch (choice)
                    {
                    case 1:
                    {
                        std::cout << std::endl;
                        int partyIndex = pickParty(postings.barracks(), roster, state);
                        if (partyIndex < 0)
                            break;
                        if (partyIsAway(state, partyIndex))
                        {
                            std::cout << postings.barracks().at(partyIndex).getName() << " is in the tower." << std::endl;
                            break;
                        }
                        std::cout << "Who joins " << postings.barracks().at(partyIndex).getName() << "? (unit id)" << std::endl;
                        roster.printRoster(postings.barracks().memberTags(), postings.camp().trainerIds(), postings.camp().traineeIds(),
                                           awayUnitIds(state, postings.barracks()));
                        int selectedUnitId = readChoice();
                        if (unitIsAway(state, postings.barracks(), selectedUnitId))
                        {
                            std::cout << roster.findUnitById(selectedUnitId).getName()
                                      << " is in the tower with their party." << std::endl;
                            break;
                        }
                        try
                        {
                            bool already = postings.barracks().teamOfUnit(selectedUnitId) == partyIndex;
                            postings.assignToParty(selectedUnitId, partyIndex, roster);
                            std::cout << roster.findUnitById(selectedUnitId).getName()
                                      << (already ? " already answers to " : " joins ")
                                      << postings.barracks().at(partyIndex).getName() << "." << std::endl;
                        }
                        catch (const std::runtime_error &e)
                        {
                            std::cout << e.what() << std::endl;
                        }
                        break;
                    }
                    case 2:
                    {
                        std::cout << std::endl;
                        int partyIndex = pickParty(postings.barracks(), roster, state);
                        if (partyIndex < 0)
                            break;
                        if (partyIsAway(state, partyIndex))
                        {
                            std::cout << postings.barracks().at(partyIndex).getName() << " is in the tower." << std::endl;
                            break;
                        }
                        std::cout << "Who leaves " << postings.barracks().at(partyIndex).getName() << "? (unit id)" << std::endl;
                        postings.barracks().at(partyIndex).printTeam(roster, awayUnitIds(state, postings.barracks()));
                        int selectedUnitId = readChoice();
                        postings.removeFromParty(partyIndex, selectedUnitId);
                        postings.barracks().at(partyIndex).printTeam(roster, awayUnitIds(state, postings.barracks()));
                        break;
                    }
                    case 3:
                    {
                        std::cout << std::endl;
                        postings.barracks().printAll(roster, awayUnitIds(state, postings.barracks()));
                        inspectUnits(roster, state, postings.barracks());
                        break;
                    }
                    case 4:
                    {
                        std::cout << std::endl;
                        std::cout << "What will this party be called?" << std::endl;
                        std::string partyName = readLine();
                        if (partyName.empty())
                            partyName = "Party " + std::to_string(postings.barracks().count() + 1);
                        postings.createParty(partyName);
                        std::cout << partyName << " forms up, empty and waiting." << std::endl;
                        break;
                    }
                    case 5:
                    {
                        std::cout << std::endl;
                        if (postings.barracks().count() <= 1)
                        {
                            std::cout << "The last party cannot be disbanded." << std::endl;
                            break;
                        }
                        int partyIndex = pickParty(postings.barracks(), roster, state);
                        if (partyIndex < 0)
                            break;
                        if (partyIsAway(state, partyIndex))
                        {
                            std::cout << postings.barracks().at(partyIndex).getName() << " is in the tower." << std::endl;
                            break;
                        }
                        std::string name = postings.barracks().at(partyIndex).getName();
                        disbandParty(postings, state, partyIndex);
                        std::cout << name << " is no more; its members answer to no one." << std::endl;
                        break;
                    }
                    case 6:
                    {
                        break;
                    }
                    default:
                    {
                        std::cout << "Invalid choice. Please try again." << std::endl;
                        break;
                    }
                    }
                    // Every round of every menu is saved (Girquell, 2026-12-18): closing the window
                    // here must not undo what was just done to the parties.
                    saveOrWarn("save.txt", state, roster, postings.barracks(), postings.camp(), saveWarning);

                } while (choice != 6);
                break;
            }
            case 3:
            {
                do
                {
                    TrainingCampMenu();
                    choice = readChoice();

                    switch (choice)
                    {
                    case 1:
                    {
                        std::cout << std::endl;
                        std::cout << "Who joins the camp as a trainer? (unit id)" << std::endl;
                        roster.printRoster(postings.barracks().memberTags(), postings.camp().trainerIds(), postings.camp().traineeIds(),
                                           awayUnitIds(state, postings.barracks()));
                        postings.camp().print(roster);
                        int selectedUnitId = readChoice();
                        if (unitIsAway(state, postings.barracks(), selectedUnitId))
                        {
                            std::cout << roster.findUnitById(selectedUnitId).getName()
                                    << " is in the tower with their party." << std::endl;
                            break;
                        }
                        try
                        {
                            postings.addTrainer(selectedUnitId, roster);
                            std::cout << "Trainer assigned to the camp." << std::endl;
                        }
                        catch (const std::runtime_error &e)
                        {
                            std::cout << e.what() << std::endl;
                        }
                        break;
                    }
                    case 2:
                    {
                        std::cout << std::endl;
                        roster.printRoster(postings.barracks().memberTags(), postings.camp().trainerIds(), postings.camp().traineeIds(),
                                           awayUnitIds(state, postings.barracks()));
                        postings.camp().print(roster);
                        std::cout << "Under which trainer? (trainer id)" << std::endl;
                        int trainerId = readChoice();

                        int traineeId = 0;
                        do {
                            std::cout << "Who becomes a trainee? (unit id, 0 to stop)" << std::endl;
                            traineeId = readChoice();
                            if (traineeId == 0)
                                break;
                            if (unitIsAway(state, postings.barracks(), traineeId))
                            {
                                std::cout << roster.findUnitById(traineeId).getName()
                                    << " is in the tower with their party." << std::endl;
                                continue;
                            }
                            try
                            {
                                postings.assignTrainee(trainerId, traineeId, roster);
                                std::cout << "Trainee assigned to the camp." << std::endl;
                            }
                            catch (const std::runtime_error &e)
                            {
                                std::cout << e.what() << std::endl;
                            }
                            // One trainee per turn of this loop, and each one saved: it runs within
                            // a single round of the camp, whose save comes only when it ends.
                            saveOrWarn("save.txt", state, roster, postings.barracks(), postings.camp(), saveWarning);
                        } while (true);
                        break;
                    }
                    case 3:
                    {
                        std::cout << std::endl;
                        std::cout << "Which trainer do you want to dismiss? (unit id)" << std::endl;
                        postings.camp().print(roster);
                        int selectedUnitId = readChoice();
                        postings.removeTrainer(selectedUnitId);
                        break;
                    }
                    case 4:
                    {
                        std::cout << std::endl;
                        std::cout << "Which trainee do you want to dismiss? (unit id)" << std::endl;
                        postings.camp().print(roster);
                        int selectedUnitId = readChoice();
                        postings.removeTrainee(selectedUnitId);
                        break;
                    }
                    case 5:
                    {
                        std::cout << std::endl;
                        std::cout << "Trainer slots owned: " << postings.camp().purchasedSlots() << std::endl;
                        std::cout << "A new slot costs " << postings.camp().nextSlotCost() << " essence. Buy it? [1] Yes  [2] No" << std::endl;
                        int selectedChoice = readChoice();
                        if (selectedChoice == 1)
                        {
                            if (state.essence >= postings.camp().nextSlotCost())
                            {
                                state.essence -= postings.camp().nextSlotCost();
                                postings.buySlot();
                                std::cout << "New trainer slot bought." << std::endl;
                            }
                            else
                                std::cout << "Not enough essence." << std::endl;
                        }
                        else if (selectedChoice != 2)
                            std::cout << "Invalid choice. Please try again." << std::endl;
                        break;
                    }
                    case 6:
                    {
                        std::cout << std::endl;
                        postings.camp().print(roster);
                        break;
                    }
                    case 7:
                    {
                        break;
                    }

                    default:
                        std::cout << "Invalid choice. Please try again." << std::endl;
                        break;
                    }
                    // Every round of every menu is saved (Girquell, 2026-12-18): closing the window
                    // here must not undo a slot bought or a trainer assigned.
                    saveOrWarn("save.txt", state, roster, postings.barracks(), postings.camp(), saveWarning);
                } while (choice != 7);
                break;
            }
            case 4:
            {
                do
                {
                    // A party due while the player is in here comes back here, not only once they
                    // are back at the main menu: otherwise it stays "already in the tower".
                    catchUpAndSave(postings, roster, state, encounters, injuries, rng, saveWarning);
                    IncursionMenu();
                    printStatus(state);
                    choice = readChoice();

                    switch (choice)
                    {
                    case 1:
                    {
                        // The party leaves with the health the dialogue prints, which is the health
                        // at the last catchUp (6c-4): brought up to now here, so that what they lose
                        // is the dialogue and not however long the tower's prompt was left open.
                        catchUpAndSave(postings, roster, state, encounters, injuries, rng, saveWarning);
                        int partyIndex = pickParty(postings.barracks(), roster, state);
                        if (partyIndex < 0)
                            break;
                        if (partyIsAway(state, partyIndex))
                        {
                            std::cout << postings.barracks().at(partyIndex).getName() << " is already in the tower." << std::endl;
                            break;
                        }
                        std::optional<Sortie> sortie = launchSortie(partyIndex, postings.barracks().at(partyIndex), roster, state, rng, nowSeconds);
                        if (sortie)
                            state.sorties.push_back(*sortie);
                        break;
                    }
                    case 2:
                    {
                        // As for a party: the scout's wound lands at the last catchUp, so that is
                        // brought up to now first, or the time the prompt was open would be rested
                        // on top of the wound at the next one.
                        catchUpAndSave(postings, roster, state, encounters, injuries, rng, saveWarning);
                        std::cout << std::endl;
                        std::cout << "Who goes up to look? (unit id)" << std::endl;
                        roster.printRoster(postings.barracks().memberTags(), postings.camp().trainerIds(), postings.camp().traineeIds(),
                                           awayUnitIds(state, postings.barracks()));
                        int scoutId = readChoice();
                        if (unitIsAway(state, postings.barracks(), scoutId))
                        {
                            std::cout << "They are already in the tower." << std::endl;
                            break;
                        }
                        // The scout's read of the odds depends on the next floor's objective, so the
                        // floor is rolled and saved before it is shown (Girquell, 2026-12-18): closing
                        // the window at "Send them up?" must not roll it again. The same roll
                        // runScoutMission would make, at the same point of the rng; it finds it cached.
                        // An id that is not on the roster is refused there, and rolls nothing here.
                        if (roster.contains(scoutId))
                        {
                            objectiveFor(state.highestFloor + 1, state, rng);
                            saveOrWarn("save.txt", state, roster, postings.barracks(), postings.camp(), saveWarning);
                        }
                        runScoutMission(scoutId, postings, roster, state, rng);
                        break;
                    }
                    case 3:
                    {
                        break;
                    }
                    default:
                    {
                        std::cout << "Invalid choice. Please try again." << std::endl;
                        break;
                    }
                    }
                    // A party sent or a scout lost must not wait for the player to leave the
                    // submenu: closing the window here would send the party home and bring the
                    // scout back to life.
                    saveOrWarn("save.txt", state, roster, postings.barracks(), postings.camp(), saveWarning);

                } while (choice != 3);
                break;
            }
            case 6:
            {
                std::cout << std::endl;
                state.necropolis.print();
                break;
            }
            case 8:
            {
                std::cout << std::endl;
                roster.printRoster(postings.barracks().memberTags(), postings.camp().trainerIds(), postings.camp().traineeIds(),
                                   awayUnitIds(state, postings.barracks()));
                ViewMenu();
                choice = readChoice();
                switch (choice)
                {
                case 1:
                {
                    inspectUnits(roster, state, postings.barracks());
                    break;
                }
                case 8:
                {
                    break;
                }
                }
                break;
            }
            case 9:
            {
                std::cout << "The tower will be waiting. Goodbye!" << std::endl;
                break;
            }
            default:
            {
                std::cout << "Invalid choice. Please try again." << std::endl;
                break;
            }
            }
            saveOrWarn("save.txt", state, roster, postings.barracks(), postings.camp(), saveWarning);
        } while (choice != 9);
        }
        catch (const std::exception &e)
        {
            std::cout << "Fatal error: " << e.what() << std::endl;
            return 1;
        }

        return 0;
    }
