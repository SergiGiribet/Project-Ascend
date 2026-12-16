// Generator draw order test. NOT part of the game build (tasks.json compiles main.cpp and src/*.cpp
// only); it only reads the resources and never touches app/save.txt. From the repo root, with
// build/ (ignored by git) as the scratch directory, and with BOTH compilers -- one alone can pass
// by luck:
//
//   mkdir -p build/generator_order && cp -r app/resources build/generator_order/
//   g++ -std=c++17 -Wall -Wextra -Wpedantic -I app/src app/tests/generator_order.cpp app/src/*.cpp -o build/generator_order/generator_order
//   (cd build/generator_order && ./generator_order)
//
// Exit 0 and "PASS" is the pass.
//
// The rule: a unit's name is drawn first and its surname second. Up to 4d32048 both draws sat in
// one expression, whose order C++ leaves open: g++ drew the surname first and clang++ the name, so
// the same seed gave different names depending on the compiler.
//
// For every seed, the expected name is drawn here by hand from an identical engine and compared
// with the one generateUnit gives. The name in the other order is drawn too: if the two orders
// never disagreed, the test could not tell them apart and would prove nothing.
#include "Generator.h"

#include <fstream>
#include <iostream>

static std::vector<std::string> readBank(const std::string &path)
{
    std::vector<std::string> bank;
    std::ifstream file(path);
    std::string line;
    while (std::getline(file, line))
        if (!line.empty())
            bank.push_back(line);
    return bank;
}

// The same draw as Generator::pickRandom, which is private.
static std::string draw(const std::vector<std::string> &bank, std::mt19937 &rng)
{
    std::uniform_int_distribution<size_t> dist(0, bank.size() - 1);
    return bank[dist(rng)];
}

int main()
{
    const std::vector<std::string> names = readBank("resources/names.txt");
    const std::vector<std::string> surnames = readBank("resources/surnames.txt");
    if (names.empty() || surnames.empty())
    {
        std::cout << "FAIL: names.txt or surnames.txt is empty or missing" << std::endl;
        return 1;
    }
    const unsigned SEEDS = 2000;

    int wrong = 0;
    int reversed = 0;     // of the wrong ones, how many are exactly the surname-first name
    int tellsApart = 0;   // seeds where the two orders give different names
    for (unsigned seed = 0; seed < SEEDS; ++seed)
    {
        std::mt19937 nameFirst(seed);
        std::string name = draw(names, nameFirst);
        std::string surname = draw(surnames, nameFirst);
        const std::string expected = name + " " + surname;

        std::mt19937 surnameFirst(seed);
        surname = draw(surnames, surnameFirst);
        name = draw(names, surnameFirst);
        const std::string other = name + " " + surname;
        if (expected != other)
            ++tellsApart;

        std::mt19937 rng(seed);
        Generator gen("resources", rng);
        const std::string got = gen.generateUnit(1, Necropolis(), SUMMON_TIERS[0]).getName();
        if (got != expected)
        {
            if (wrong < 3)
                std::cout << "seed " << seed << ": expected " << expected << ", got " << got << std::endl;
            ++wrong;
            if (got == other)
                ++reversed;
        }
    }

    std::cout << wrong << " wrong names in " << SEEDS << " seeds, " << reversed
              << " of them drawn surname first; the two orders differ in " << tellsApart << std::endl;
    if (tellsApart == 0)
    {
        std::cout << "FAIL: the two orders never differ, the case is not exercised" << std::endl;
        return 1;
    }
    if (wrong > 0)
    {
        std::cout << "FAIL" << std::endl;
        return 1;
    }
    std::cout << "PASS" << std::endl;
    return 0;
}
