#ifndef TOURNAMENT_H
#define TOURNAMENT_H

#include "game.h"

#define PLAYER_COUNT 6
#define GAME_COUNT 15

int tournament_run(const Player *players, int move_ms, long memory_mb);

#endif
