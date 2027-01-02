#include "referee.h"
#include "bot.h"
#include "sync.h"

#include <stdio.h>
#include <string.h>

static Bot referee;
static pthread_mutex_t referee_mutex = PTHREAD_MUTEX_INITIALIZER;

int referee_start(const char *path, long memory_mb)
{
    if (bot_start(&referee, "referee", path, memory_mb) < 0) {
        return -1;
    }
    if (bot_setup(&referee, 20) < 0) {
        bot_stop(&referee);
        return -1;
    }
    return 0;
}

int referee_stop(void)
{
    return bot_stop(&referee);
}

static bool is_square(char column, char row)
{
    if (column < 'a' || column > 'h') {
        return false;
    }
    if (row < '1' || row > '8') {
        return false;
    }
    return true;
}

static bool read_move(const char *line, char *move)
{
    size_t length = 0;

    while (line[length] != '\0' && line[length] != ':') {
        length = length + 1;
    }
    if (line[length] != ':') {
        return false;
    }
    if (length != 4 && length != 5) {
        return false;
    }
    if (!is_square(line[0], line[1])) {
        return false;
    }
    if (!is_square(line[2], line[3])) {
        return false;
    }
    memcpy(move, line, length);
    move[length] = '\0';
    return true;
}

static int read_legal_moves(Position *position)
{
    char line[LINE_SIZE];
    char move[MOVE_SIZE];
    int expected;

    position->count = 0;
    while (1) {
        if (bot_read_line(&referee, line, sizeof(line)) < 0) {
            return -1;
        }
        if (sscanf(line, "Nodes searched: %d", &expected) == 1) {
            break;
        }
        if (read_move(line, move)) {
            if (position->count == MAX_LEGAL_MOVES) {
                fprintf(stderr, "referee: too many moves\n");
                return -1;
            }
            strcpy(position->legal_moves[position->count], move);
            position->count = position->count + 1;
        }
    }

    if (position->count != expected) {
        fprintf(stderr, "referee: read %d moves but expected %d\n",
                position->count, expected);
        return -1;
    }
    return 0;
}

static int read_check(Position *position)
{
    char line[LINE_SIZE];
    char square[MOVE_SIZE];

    if (bot_send(&referee, "d\n") < 0) {
        return -1;
    }
    if (bot_wait_for(&referee, "Checkers:", line, sizeof(line)) < 0) {
        return -1;
    }
    if (sscanf(line, "Checkers: %7s", square) == 1) {
        position->in_check = true;
    }
    return 0;
}

static int look_at_position(const char *moves, Position *position)
{
    position->in_check = false;
    bot_set_deadline(&referee, REPLY_LIMIT_MS);

    if (bot_send_position(&referee, moves) < 0) {
        return -1;
    }
    if (bot_send(&referee, "go perft 1\n") < 0) {
        return -1;
    }
    if (read_legal_moves(position) < 0) {
        return -1;
    }
    if (position->count == 0) {
        return read_check(position);
    }
    return 0;
}

int referee_look(const char *moves, Position *position)
{
    int status;

    sync_lock(&referee_mutex);
    status = look_at_position(moves, position);
    sync_unlock(&referee_mutex);
    return status;
}

bool referee_is_legal(const Position *position, const char *move)
{
    int i;

    for (i = 0; i < position->count; i++) {
        if (strcmp(position->legal_moves[i], move) == 0) {
            return true;
        }
    }
    return false;
}
