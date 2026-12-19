#ifndef UTILS_H
#define UTILS_H

#include <functional>
#include <optional>
#include <random>
#include <string>
#include <vector>
#include <ctime>

struct GameState;   // applyTimeScale; GameState.h includes far more than this header needs.

constexpr const char *COLOR_RESET   = "\x1b[0m";
constexpr const char *COLOR_GREEN   = "\x1b[32m";
constexpr const char *COLOR_YELLOW  = "\x1b[33m";
constexpr const char *COLOR_RED     = "\x1b[31m";
constexpr const char *COLOR_CYAN    = "\x1b[36m";
constexpr const char *COLOR_MAGENTA = "\x1b[35m";
constexpr const char *COLOR_BLUE    = "\x1b[34m";


int readChoice();
// Pre: None
// Post: Prints the input prompt "> " and reads an integer from standard input; returns it, or 0
//       if the input was not a number. Either way it then discards the REST OF THE LINE, so one
//       call consumes exactly one line -- which is what lets it be interleaved with readLine
//       without leaving a stray newline for the next reader to trip over. The cost is that
//       several numbers on one line no longer queue up as several answers.
//       Throws std::runtime_error if the input stream is closed (EOF).

std::string readLine();
// Pre: None
// Post: Reads a line from standard input and returns it without the newline; an empty line comes
//       back as an empty string, which callers are expected to read as "no answer" and fill in a
//       default for. Throws std::runtime_error if the input stream is closed (EOF).

std::string pickRandom(const std::vector<std::string> &v, std::mt19937 &rng,
                       const std::string &avoid = "");
// Pre: v must not be empty (throws std::runtime_error otherwise).
// Post: Returns a uniformly random element of v, re-drawing while it equals `avoid` -- so a
//       caller that feeds back the line it printed last never gets the same one twice in a row.
//       A one-element list is returned as it is, avoid or not: the guard against an endless
//       re-draw matters more than the repetition. Callers that pass nothing are unaffected.

void enableConsoleColors();
// Pre: None
// Post: Enables ANSI escape sequence processing (colors) in the Windows console;
//       silently does nothing if the console does not support it (e.g. redirected output).
//       Does nothing at all outside Windows, whose terminals already speak ANSI.

long long nowSeconds();
// Pre: None
// Post: Returns the number of seconds since the Unix epoch, read from the system clock -- the
//       wall clock, not a monotonic one, because a sortie has to be able to say "they left at
//       16:00" and still mean it tomorrow, with the game closed. The cost is that the player can
//       move it: the game never reads it directly for a time in the tower, but turns how far it has
//       moved FORWARD into game time (advanceClock), so winding it back moves nothing, and winding it
//       forward while the game is closed is not preventable and is accepted.

// Where the real time comes from. The game passes nowSeconds; a test passes its own, so that it does
// not have to wait for the computer's clock or change it.
using RealClock = std::function<long long()>;

const char *timeScaleVariable();
// Pre: None
// Post: Returns the environment variable ASCEND_TIME_SCALE, or nullptr if it is not set. Read every
//       time it is called: the game calls it once, as it starts.

int chooseTimeScale(const char *variable, std::optional<int> saved);
// Pre: saved, if it has a value, is between GameState::MIN_SCALE and MAX_SCALE (loadGame refuses a
//      save whose scale is not).
// Post: Returns the scale the game runs at: the variable if it is set, whatever the save says; if it
//       is not, the saved one (a game that goes on); and with neither, GameState::NEW_GAME_SCALE (a
//       new game). A variable that is set has to be a whole number between MIN_SCALE and MAX_SCALE,
//       written as nothing else, or this throws std::runtime_error naming it: the game does not
//       start at a scale nobody asked for. At scale 1 a sortie takes real hours; the scale is what
//       lets a test, a bot or a playtest take a sample at all.

void applyTimeScale(GameState &state, const char *variable, bool returning);
// Pre: If returning, state is a game loadGame has just loaded, so its scale is between
//      GameState::MIN_SCALE and MAX_SCALE.
// Post: The variable is never saved over a game that exists (Girquell, 2026-12-19). If returning and
//       the variable is set, state.scaleThisRun becomes it and state.scale, the one the save keeps,
//       does not change; if returning and it is not set, nothing changes. If not returning (a new
//       game), state.scale becomes the variable if it is set, otherwise GameState::NEW_GAME_SCALE,
//       and the save keeps that. A bad variable throws std::runtime_error as chooseTimeScale does,
//       and then state does not change.

std::tm localTime(std::time_t t);
// Pre: None
// Post: Returns t broken down into local calendar time. This is the one place that knows each
//       platform's thread-safe variant: localtime_s on Windows, localtime_r everywhere else.


#endif
