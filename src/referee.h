#ifndef REFEREE_H
#define REFEREE_H

#include <stdbool.h>

#define MAX_LEGAL_MOVES 256
#define MOVE_SIZE 8

typedef struct {
    char legal_moves[MAX_LEGAL_MOVES][MOVE_SIZE];
    int count;
    bool in_check;
} Position;

int referee_start(const char *path, long memory_mb);
int referee_stop(void);
int referee_look(const char *moves, Position *position);
bool referee_is_legal(const Position *position, const char *move);

#endif
