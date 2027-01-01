#include "referee.h"
#include "bot.h"

#include <stdio.h>
#include <string.h>

static Bot referee;

int referee_start(const char *stockfish, long mem_mb)
{
    if (bot_start(&referee, "referee", stockfish, mem_mb) < 0)
        return -1;
    if (bot_init_uci(&referee, -1) < 0) {
        bot_stop(&referee);
        return -1;
    }
    return 0;
}

int referee_stop(void)
{
    return bot_stop(&referee);
}

/* Move lines look like "e2e4: 1" or "e7e8q: 1". Returns false for others. */
static bool parse_move_line(const char *line, char move[MOVE_LEN])
{
    size_t n = strcspn(line, ":");
    if (line[n] != ':' || (n != 4 && n != 5))
        return false;
    if (line[0] < 'a' || line[0] > 'h' || line[1] < '1' || line[1] > '8' ||
        line[2] < 'a' || line[2] > 'h' || line[3] < '1' || line[3] > '8')
        return false;
    memcpy(move, line, n);
    move[n] = '\0';
    return true;
}

int referee_look(const char *moves, Position *pos)
{
    char line[LINE_MAX_LEN];

    pos->count = 0;
    pos->in_check = false;

    if (bot_send(&referee, "position startpos%s%s",
                 *moves ? " moves " : "", moves) < 0 ||
        bot_send(&referee, "go perft 1") < 0)
        return -1;

    /* The list ends with a "Nodes searched: N" line. */
    for (;;) {
        if (bot_read_line(&referee, line, sizeof line) < 0)
            return -1;
        if (strncmp(line, "Nodes searched:", 15) == 0)
            break;
        if (pos->count < MAX_LEGAL &&
            parse_move_line(line, pos->legal[pos->count]))
            pos->count++;
    }

    /* N must match what we parsed, or the output format is not what we expect. */
    int nodes;
    if (sscanf(line, "Nodes searched: %d", &nodes) != 1 || nodes != pos->count) {
        fprintf(stderr, "referee: parsed %d moves, but got \"%s\"\n",
                pos->count, line);
        return -1;
    }
    if (pos->count > 0)
        return 0;

    /* No legal moves: checkmate if a piece gives check, otherwise stalemate.
     * "d" is sent only now, because Stockfish may answer it before perft. */
    if (bot_send(&referee, "d") < 0 ||
        bot_wait_for(&referee, "Checkers:", line, sizeof line) < 0)
        return -1;
    const char *checkers = line + strlen("Checkers:");
    pos->in_check = checkers[strspn(checkers, " ")] != '\0';
    return 0;
}

bool referee_is_legal(const Position *pos, const char *move)
{
    for (int i = 0; i < pos->count; i++)
        if (strcmp(pos->legal[i], move) == 0)
            return true;
    return false;
}
