#include "tournament.h"

#include <stdio.h>

static const int schedule[GAME_COUNT][2] = {
    {0, 5}, {1, 4}, {2, 3},
    {4, 0}, {5, 3}, {1, 2},
    {0, 3}, {2, 4}, {5, 1},
    {2, 0}, {3, 1}, {4, 5},
    {0, 1}, {5, 2}, {3, 4}
};

static void print_result(int number, const Player *white, const Player *black,
                         const GameResult *result)
{
    if (result->winner == WHITE) {
        printf("Game %d result: %s beat %s (%s) after %d half-moves\n", number,
               white->name, black->name, result->reason, result->half_moves);
    } else if (result->winner == BLACK) {
        printf("Game %d result: %s beat %s (%s) after %d half-moves\n", number,
               black->name, white->name, result->reason, result->half_moves);
    } else {
        printf("Game %d result: %s drew with %s (%s) after %d half-moves\n",
               number, white->name, black->name, result->reason,
               result->half_moves);
    }
}

int tournament_run(const Player *players, int move_ms, long memory_mb)
{
    const Player *white;
    const Player *black;
    GameResult result;
    int i;

    for (i = 0; i < GAME_COUNT; i++) {
        white = &players[schedule[i][0]];
        black = &players[schedule[i][1]];
        if (game_play(i + 1, white, black, move_ms, memory_mb, &result) < 0) {
            return -1;
        }
        print_result(i + 1, white, black, &result);
    }
    return 0;
}
