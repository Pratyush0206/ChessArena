#ifndef GAME_H
#define GAME_H

#define MAX_HALF_MOVES 200
#define GRACE_MS 500

#define WHITE 0
#define BLACK 1
#define DRAW 2

typedef struct {
    const char *name;
    const char *path;
    int skill;
} Player;

typedef struct {
    int winner;
    const char *reason;
    int half_moves;
} GameResult;

int game_play(int number, const Player *white, const Player *black,
              int move_ms, long memory_mb, GameResult *result);

#endif
