/* The referee: a Stockfish process that says which moves are legal. */
#ifndef REFEREE_H
#define REFEREE_H

#include <stdbool.h>

#define MAX_LEGAL 256       /* no chess position has more than 218 moves */
#define MOVE_LEN  8         /* "e7e8q" and its '\0', with room to spare */

typedef struct {
    char legal[MAX_LEGAL][MOVE_LEN];
    int count;              /* 0 means the game is over */
    bool in_check;          /* only filled in when count is 0 */
} Position;

int referee_start(const char *stockfish, long mem_mb);
int referee_stop(void);

/* Look at the position after `moves` (space separated, "" at the start).
 * Returns -1 if the referee itself failed. */
int referee_look(const char *moves, Position *pos);

bool referee_is_legal(const Position *pos, const char *move);

#endif
