#ifndef TOURNAMENT_H
#define TOURNAMENT_H

#include "game.h"

#define PLAYER_COUNT 6
#define GAME_COUNT 15
#define MAX_WORKERS 16

int tournament_run(const Player *players, int worker_count, int move_ms,
                   long memory_mb);

#endif
