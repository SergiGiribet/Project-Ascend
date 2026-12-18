#include "Necropolis.h"

#include <iostream>
#include <stdexcept>

Necropolis::Necropolis() : records_() {}

DeathRecord makeDeathRecord(const Unit &unit, int floor, const std::string &cause, int turn)
{
    return {unit.getName(), floor, cause, turn, unit.getSkills()};
}

void Necropolis::addDeath(const Unit &unit, int floor, const std::string &cause, int turn)
{
    records_.push_back(makeDeathRecord(unit, floor, cause, turn));
}

void Necropolis::addRecord(const DeathRecord &record)
{
    records_.push_back(record);
}

bool Necropolis::empty() const
{
    return records_.empty();
}

const DeathRecord &Necropolis::pickRandom(std::mt19937 &rng) const
{
    if (records_.empty())
        throw std::runtime_error("The necropolis is empty.");
    std::uniform_int_distribution<size_t> dist(0, records_.size() - 1);
    return records_[dist(rng)];
}

void Necropolis::print() const
{
    if (records_.empty())
    {
        // True whoever is up there: a party's dead are not here until the party is back.
        std::cout << "The Necropolis is empty. No name has been written here... yet." << std::endl;
        return;
    }

    std::cout << "=== The Necropolis (" << records_.size() << " fallen) ===" << std::endl;
    for (const DeathRecord &r : records_)
    {
        std::cout << "  " << r.name;

        if (!r.skills.empty())
        {
            std::cout << ", ";
            bool first = true;
            for (const std::string &skill : r.skills)
            {
                if (!first)
                    std::cout << " and ";
                std::cout << skill;
                first = false;
            }
        }

        std::cout << " - fell on floor " << r.floorDied;
        if (r.turn > 0) // a scout's grave has no sortie to name
            std::cout << " (sortie " << r.turn << ")";
        std::cout << ", " << r.cause << "." << std::endl;
    }
}

const std::vector<DeathRecord> &Necropolis::records() const
{
    return records_;
}