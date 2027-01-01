/* One game between two bots. */
#ifndef GAME_H
#define GAME_H

#define MAX_HALF_MOVES 200  /* the game is a draw when this is reached */

typedef struct {
    const char *name;
    const char *path;       /* program to run */
    int skill;              /* Stockfish "Skill Level" */
} Player;

typedef struct {
    int winner;             /* 0 = White, 1 = Black, -1 = draw */
    const char *reason;
    int half_moves;
} GameResult;

/* Play a full game. Returns -1 if it could not be refereed. */
int game_play(const Player *white, const Player *black, int move_ms,
              long mem_mb, GameResult *result);

#endif
