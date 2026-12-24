#include "Roster.h"
#include "Utils.h"

#include <algorithm>
#include <iostream>
#include <stdexcept>

// Constructor -------------------------------------------------------------------------------------------------------------------------------------------------------------------

Roster::Roster() : units_() {}

// Consultors ------------------------------------------------------------------------------------------------------------------------------------------------------------------------

Unit &Roster::findUnitById(int id)
{
    for (auto &unit : units_)
    {
        if (unit.getId() == id)
        {
            return unit;
        }
    }
    throw std::runtime_error("Unit with id " + std::to_string(id) + " not found.");
}

const Unit &Roster::findUnitById(int id) const
{
    for (const auto &unit : units_)
    {
        if (unit.getId() == id)
        {
            return unit;
        }
    }
    throw std::runtime_error("Unit with id " + std::to_string(id) + " not found.");
}

bool Roster::contains(int id) const
{
    for (const auto &unit : units_)
    {
        if (unit.getId() == id)
        {
            return true;
        }
    }
    return false;
}

 int Roster::size() const
{
    return static_cast<int>(units_.size());
}

const std::vector<Unit> &Roster::units() const
{
    return units_;
}

// Modifiers ------------------------------------------------------------------------------------------------------------------------------------------------------------------------
void Roster::addUnit(const Unit &unit)
{
    units_.push_back(unit);
}

void Roster::removeUnitById(int id)
{
    units_.erase(std::remove_if(units_.begin(), units_.end(),
                                [id](const Unit &unit)
                                { return unit.getId() == id; }),
                 units_.end());
}


void Roster::mend(long long amount, const std::vector<int> &notMendingIds)
{
    for (Unit &u : units_)
    {
        if (std::find(notMendingIds.begin(), notMendingIds.end(), u.getId()) != notMendingIds.end())
            continue;
        // Capped here, in long long: a year of rest is worth more HP than an int is sure to hold.
        const Stats s = u.getStats();
        const long long missing = std::max<long long>(0, s.getMaxHealth() - s.getHealth());
        u.heal(static_cast<int>(std::min(amount, missing)));
    }
}

// Display ------------------------------------------------------------------------------------------------------------------------------------------------------------------------
std::string towerLine(const Unit &unit, const std::string &partyName)
{
    return "  [" + std::to_string(unit.getId()) + "] " + unit.getName() + " (" + std::to_string(unit.getRace())
           + "*) [" + partyName + ", in the tower]";
}

void Roster::printRoster(const std::map<int, std::string> &partyTags, const std::vector<int> &trainerIds,
                         const std::vector<int> &traineeIds, const std::vector<int> &awayIds) const
{
    if (units_.empty())
    {
        std::cout << "The roster is empty. Invoke someone." << std::endl;
        return;
    }

    std::cout << "Roster (" << units_.size() << " units):" << std::endl;
    for (const auto &unit : units_)
    {
        std::map<int, std::string>::const_iterator party = partyTags.find(unit.getId());
        const bool away = party != partyTags.end()
                          && std::find(awayIds.begin(), awayIds.end(), unit.getId()) != awayIds.end();
        if (away)
            std::cout << COLOR_CYAN << towerLine(unit, party->second) << COLOR_RESET;
        else
        {
            bool isTrainer = std::find(trainerIds.begin(), trainerIds.end(), unit.getId()) != trainerIds.end();
            bool isTrainee = std::find(traineeIds.begin(), traineeIds.end(), unit.getId()) != traineeIds.end();

            std::string tag;
            const char *lineColor = COLOR_RESET; // what the line goes back to after the health
            if (party != partyTags.end())
            {
                lineColor = COLOR_CYAN;
                std::cout << lineColor;
                tag = " [" + party->second + "]";
            }
            else if (isTrainer)
            {
                lineColor = COLOR_MAGENTA;
                std::cout << lineColor;
                tag = " [trainer]";
            }
            else if (isTrainee)
            {
                lineColor = COLOR_BLUE;
                std::cout << lineColor;
                tag = " [trainee]";
            }

            const Stats s = unit.getStats();
            std::cout << "  [" << unit.getId() << "] " << unit.getName()
                      << " (" << unit.getRace() << "*)"
                      << " - Lv " << unit.getLevel()
                      << " - " << healthFigure(s.getHealth(), s.getMaxHealth(), lineColor)
                      << " - XP " << unit.getExperience();
            if (!tag.empty())
                std::cout << tag << COLOR_RESET;
        }

        // The injuries it has here, for anyone: for a unit in the tower, the ones it left with.
        const std::vector<Injury> &inj = unit.getInjuries();
        if (!inj.empty())
        {
            std::cout << " " << COLOR_RED << "{";
            bool firstInjury = true;
            for (const Injury &injury : inj)
            {
                if (!firstInjury)
                    std::cout << ", ";
                std::cout << injuryLabel(injury);
                firstInjury = false;
            }
            std::cout << "}" << COLOR_RESET;
        }
        std::cout << std::endl;
    }
}
