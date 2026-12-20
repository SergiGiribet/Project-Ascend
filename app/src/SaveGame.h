#ifndef SAVEGAME_H
#define SAVEGAME_H

#include "Barracks.h"
#include "TrainingCamp.h"
#include "Roster.h"
#include "GameState.h"

#include <chrono>
#include <optional>
#include <string>

void saveGame(const std::string &path, const GameState &state, const Roster &roster,
              const Barracks &barracks, const TrainingCamp &camp);
// Pre: None.
// Post: Writes the whole game to path, replacing whatever was there. One slot, always: the
//       save exists so the player can close the game, not so they can undo a death.
//       It starts with "version 5" and its last line is "[end]", written after everything else, so
//       that a save that stops early can be told from one that is whole (loadGame).
//       It is written whole to path + ".tmp", in the same folder, and only once every byte is
//       there is that file renamed over path. Until then path is not touched, so a save cut
//       short -- the process killed, the disk full -- leaves the previous save as it was, and a
//       .tmp left behind is written over by the next save. Throws std::runtime_error, with path
//       left as it was, if the .tmp cannot be opened or written, or cannot replace path.
//       The game does not call it directly but through saveOrWarn, so that a save that fails
//       never stops it.

// When a failed save is told (decided by Girquell, 2026-12-18). The game warns and goes on, and saves
// every round, so a lasting failure -- a full disk -- would repeat the warning every round. It is told
// the first time, then again only once REMIND_EVERY has gone by since it was last told, for as long as
// saves keep failing; a save that works starts it over, and the next failure is told at once.
class SaveWarning
{
public:
    // steady_clock, not system_clock: the player changing the date must not bring the warning back
    // early, or keep it away.
    using Clock = std::chrono::steady_clock;

    // How long the warning stays quiet while saves keep failing. Real time, not game time.
    static constexpr std::chrono::minutes REMIND_EVERY{5};

    bool failed(Clock::time_point now);
    // Pre: now is not earlier than any time passed before.
    // Post: Returns whether the save that just failed is to be told: it is the first since the game
    //       started or since the last save that worked, or REMIND_EVERY or more has gone by since the
    //       last one told. If it is, that is the new last one told.

    void succeeded();
    // Pre: None.
    // Post: The next failed save is told whatever the time.

private:
    std::optional<Clock::time_point> lastTold_;
};

bool saveOrWarn(const std::string &path, const GameState &state, const Roster &roster,
                const Barracks &barracks, const TrainingCamp &camp, SaveWarning &warning,
                SaveWarning::Clock::time_point now = SaveWarning::Clock::now());
// Pre: None.
// Post: Saves with saveGame and returns true, telling `warning` that it worked (it prints nothing).
//       If saveGame throws std::runtime_error it returns false and the game goes on; if
//       warning.failed(now) says so it first prints "Progress could not be saved. Anything saved
//       before is untouched." on a line of its own. The line holds whether or not anything was
//       saved before, because saveGame leaves path as it was. Anything else saveGame throws goes
//       through. `now` is a parameter so that the tests do not have to wait for the clock.

bool loadGame(const std::string &path, GameState &state, Roster &roster,
              Barracks &barracks, TrainingCamp &camp);
// Pre: state, roster, barracks and camp should be empty; loading into a game in progress is not
//      supported.
// Post: Fills all four from the file and returns true. Returns FALSE and touches nothing if
//       the file does not exist -- that is not an error, it is a first run. A path that exists and
//       cannot be read -- not a regular file, no permission, locked, or whether it exists cannot be
//       told -- throws std::runtime_error naming it, and so does a read that fails before the end.
//       A "\r" at the end of a line, from CRLF line endings, is taken off before anything else.
//       A file that exists has to start with its version line, exactly "version 1" to "version 5",
//       or loading throws std::runtime_error -- an empty one too. A UTF-8 byte order
//       mark before it is skipped.
//       A version 2 or later save has to end with an "[end]" line, exactly that, with nothing but blank
//       lines after it, or loading throws std::runtime_error: it stopped early, and whatever was after
//       the cut is not guessed at. A version 1 save, from before the marker, loads without one and is
//       refused with one.
//       A version 3 or 4 save has to say the game clock and its scale ("clock", "scale"), and the last
//       computer time the game saw ("lastSeen", above 0), and each of its sorties when it left
//       ("departed"), or loading throws std::runtime_error. A version 1 or 2 save, from before the clock, is refused with
//       either; it loads at scale 1, the one it was played at, with the clock at the last computer
//       time it had seen (lastSeen, or a sortie's departure if one is later), so that every sortie left at
//       the same moment as before. Whatever the version, loading throws std::runtime_error if
//       the scale is below GameState::MIN_SCALE or above MAX_SCALE, the clock is below 0, or a sortie
//       left before 0 or after the clock. Every sortie in a version 3 or 4 save has its estimate,
//       above 0, or loading throws std::runtime_error; one from an older save is refused
//       with one, and gets sortieMinutes.
//       Every sortie in a version 4 save has its "played" and its "result" (ongoing, cleared or lost),
//       and they fit its floor: played is 0 exactly when it has no floor state, a result other than
//       ongoing comes after at least one step, and the floor state is one its floor's objective can
//       reach in that many calls -- a Hold's or a Rescue's round is played (one less if the floor took
//       the last of them mid-round), a Retrieve's passes are played - 1, counts are not below 0, and
//       essence above 0 only on a floor taken (result cleared: a floor pays in the call that takes it)
//       -- or loading throws std::runtime_error naming the sortie. A save older than version 4 is refused
//       with either line, and with a sortie on its floor: the game never wrote one. Its sorties load
//       not entered and going (played 0, ongoing).
//       A [sortiereport] block after a [sortie] is what the scout had said as that sortie left; one
//       before any [sortie] throws std::runtime_error, and so do two for one sortie and one in a
//       save older than version 3. A sortie from such a save gets the [report] of its floor, if
//       there is one. The scale loaded and written is the game's own,
//       state.scale; state.scaleThisRun is never written, and ASCEND_TIME_SCALE is main's
//       business (applyTimeScale), not this function's. Parties are
//       written after the units they hold, and so is the training camp, so that every member
//       already exists on the roster by the time something asks for it.
//       A sortie from a save older than Sortie::number gets the next numbers in
//       state.incursionCount, in the order of the list, so loading the same file twice gives the
//       same numbers.
//       The [climber] and [fallen] blocks after a [sortie] go back into that sortie, in the order
//       written; one before any [sortie] throws std::runtime_error, and so does a [fallen] without
//       an id. No two sorties name the same party; a sortie carries its party exactly when it is
//       on its floor (has a mission line); and one that carries it loads only if every member of
//       that party is in it exactly once, as a [climber] or as a [fallen], and nobody else is.
//       Otherwise loading throws std::runtime_error, naming the unit, party or sortie concerned.
//       A save from before these blocks loads only if none of its sorties had entered its floor.
//       The calendar is not stored: when a sortie is back is worked out from it (returnAt).
//       A version 5 save has to say where rest was counted to ("rested", in game seconds), or loading
//       throws std::runtime_error; a save older than version 5 is refused with it, and gets the nearest
//       event still pending, no later than the clock: for each sortie, returnAt if it is over and
//       nextCallAt if it is going -- the clock itself if there are none (6c-4). Whatever the version,
//       loading throws std::runtime_error if rested is below 0, after the clock, or after one of those
//       events (at it is allowed).
//       Whatever the version, a [unit] or a [climber] whose hp is below 1 or above its maxHp (so a
//       maxHp below 1 too) throws std::runtime_error naming the unit: the game never wrote one.


#endif