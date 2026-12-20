// GameState (GDD §3.4) bundles the progress that persists between incursions: the tower record,
// how many incursions have been launched, the essence economy, and the Necropolis (the memory
// of the fallen). The roster and the team live in main and are passed around separately.

#ifndef GAMESTATE_H
#define GAMESTATE_H

#include <map>
#include <optional>
#include <vector>

#include "Necropolis.h"
#include "Objective.h"
#include "Scouting.h"
#include "Sortie.h"

struct GameState {
    int highestFloor = 0;                       // Highest tower floor ever cleared this session; never decreases.
    int incursionCount = 0;                     // The number of the last sortie sent; the next one gets
                                                // the one after. It says nothing about which sortie is
                                                // being played: with two out, ask Sortie::number.
    Necropolis necropolis;                      // Registry of the fallen; feeds hook generation. A party's
                                                // dead enter it when the party is back, not when they fall.
    int essence = 25;                           // The tower's currency. Earned by clearing floors (+floor number,
                                                // home when the party is back),
                                                // spent on summoning (SummonTier::price) and on training-camp trainer
                                                // slots. Entering costs nothing: the entry toll was dropped on
                                                // 2026-09-02 because under sorties it taxed the only action the
                                                // game offers and left income flat at +1 whatever the depth.
                                                // You pay to enter in people, not in essence, and scouting too.
    int nextUnitId = 1;                         // The id the next summoned unit gets. Lives here and not in
                                                // main because it has to survive a save: reload with it reset
                                                // and the next unit reuses a living unit's id, which quietly
                                                // corrupts every party and every death record.
    std::map<int, Objective> floorObjectives;   // Each floor keeps the mission it was given until
                                                // someone faces it. Persisting them is what lets
                                                // scouted knowledge survive leaving the tower.
    std::map<int, Report> floorReports;         // What a scout claimed about each floor, kept so the
                                                // truth can name them when the floor proves otherwise.
    std::vector<Sortie> sorties;                // Parties currently inside the tower, each with what has
                                                // happened to it up there and has not reached home yet.
    long long lastSeen = 0;                     // nowSeconds() the last time the game looked at the clock:
                                                // REAL seconds, and only ever used to tell how much real
                                                // time has gone by since (advanceClock).
    long long clock = 0;                        // The game's own clock, in GAME seconds. Every time in the
                                                // tower is read from it -- when a party left, when it is
                                                // due -- and never from the computer's. advanceClock is
                                                // the only thing that moves it, and only forwards.
    long long rested = 0;                       // GAME seconds: how far rest has been counted. Every unit
                                                // at home -- not in the tower -- has the health it had at
                                                // this second, and mends from here on (restUntil). Never
                                                // after clock, and never after an event still pending: a
                                                // call owed (nextCallAt) or a return (returnAt). catchUp
                                                // brings it to clock; launchSortie moves the clock and not
                                                // this, so a party leaves with the health it was shown.
    int scale = 1;                             // How many game seconds go by for each real one: the
                                                // game's own, the one the save keeps. A new game starts
                                                // at ASCEND_TIME_SCALE if it is set, otherwise at
                                                // NEW_GAME_SCALE, and keeps it (applyTimeScale). 1 here
                                                // because a save from before the clock (version 1 or 2)
                                                // loads with 1: that game was played at 1 and must not
                                                // speed up.
    std::optional<int> scaleThisRun;            // NOT saved. ASCEND_TIME_SCALE over a game that already
                                                // exists: the clock runs at it for this run only, from
                                                // the moment the game opens -- the time it was closed
                                                // went by at `scale` (QA, #24) -- and the save keeps
                                                // `scale` (Girquell, 2026-12-19). Empty when nothing
                                                // overrides `scale`.
    bool caughtUpThisRun = false;               // NOT saved. Whether catchUp has run yet in this run of the
                                                // game: its first call is the one that tells what happened
                                                // while the game was closed ("While you were away"). A
                                                // game opened again starts with it false, like any run.

    static constexpr int MIN_SCALE = 1;         // A scale outside these refuses to load or to start:
    static constexpr int MAX_SCALE = 1000;      // below 1 time stops or runs back, and far above 1000
                                                // nothing is a test any more.
    static constexpr int NEW_GAME_SCALE = 1;    // Normal speed (Girquell, 2026-12-19). The playtest's 10
                                                // is ASCEND_TIME_SCALE=10, not this. The ONE place the
                                                // default lives.
};

#endif
