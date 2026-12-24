#include "Utils.h"
#include "GameState.h"

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

#include <iostream>
#include <limits>
#include <stdexcept>
#include <chrono>
#include <cstdlib>
#include <algorithm>
#include <string>

const char *healthColor(int health, int maxHealth)
{
    if (health >= maxHealth)
        return "";
    // In long long: twice a health need not fit in an int.
    return 2LL * health >= maxHealth ? COLOR_YELLOW : COLOR_RED;
}

std::string healthFigure(int health, int maxHealth, const char *lineColor)
{
    const std::string text = "HP " + std::to_string(health) + "/" + std::to_string(maxHealth);
    const std::string color = healthColor(health, maxHealth);
    return color.empty() ? text : color + text + lineColor;
}

int readChoice()
{
    std::cout << "> ";
    int c;
    if (!(std::cin >> c))
    {
        if (std::cin.eof())
            throw std::runtime_error("Input stream is closed.");

        std::cin.clear();
        c = 0;
    }
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(), '\n');
    return c;
}

std::string readLine()
{
    std::string line;
    if (!std::getline(std::cin, line))
    {
        if (std::cin.eof())
            throw std::runtime_error("Input stream is closed.");
        else
            throw std::runtime_error("Error reading input.");
    }
    return line;
}

std::string pickRandom(const std::vector<std::string> &v, std::mt19937 &rng,
                       const std::string &avoid) // the default lives in the header, not here
{
    if (v.empty())
        throw std::runtime_error("pickRandom: the list is empty.");
    std::uniform_int_distribution<size_t> dist(0, v.size() - 1);
    std::string picked = v[dist(rng)];
    if (v.size() > 1)
        while (picked == avoid)
            picked = v[dist(rng)];
    return picked;
}

void enableConsoleColors() {
    #ifdef _WIN32
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (out != INVALID_HANDLE_VALUE && GetConsoleMode(out, &mode))
        SetConsoleMode(out, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    #endif
}

long long nowSeconds()
{
    std::chrono::system_clock::time_point now = std::chrono::system_clock::now();
    std::chrono::seconds since = std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch());
    return since.count();
}

std::tm localTime(std::time_t t)
{
    std::tm tm{};
    #ifdef _WIN32
    localtime_s(&tm, &t);
    #else
    localtime_r(&t, &tm);
    #endif
    return tm;
}

// MSVC deprecates getenv because the pointer it returns can be invalidated by a later putenv in
// the same process. Nothing in the game ever sets an environment variable, and chooseTimeScale reads
// the value before anything else can.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996)
#endif
const char *timeScaleVariable()
{
    return std::getenv("ASCEND_TIME_SCALE");
}
#ifdef _MSC_VER
#pragma warning(pop)
#endif

int chooseTimeScale(const char *variable, std::optional<int> saved)
{
    if (variable == nullptr)
        return saved ? *saved : GameState::NEW_GAME_SCALE;

    // Digits only, and few enough that the number cannot overflow before it is compared: "10x", "+10",
    // " 10" and "" are refused like "0" and "5000", not read as whatever atoi would make of them.
    const std::string text = variable;
    const bool digits = !text.empty() && text.size() <= 9
                        && text.find_first_not_of("0123456789") == std::string::npos;
    const int scale = digits ? std::stoi(text) : 0;
    if (scale < GameState::MIN_SCALE || scale > GameState::MAX_SCALE)
        throw std::runtime_error("ASCEND_TIME_SCALE has to be a whole number from "
                                 + std::to_string(GameState::MIN_SCALE) + " to "
                                 + std::to_string(GameState::MAX_SCALE) + ": \"" + text + "\"");
    return scale;
}
