#include "game.h"
#include "bot.h"
#include "referee.h"

#include <stdio.h>
#include <string.h>

static void set_result(GameResult *r, int winner, const char *reason)
{
    r->winner = winner;
    r->reason = reason;
}

/* Ask for a move. Returns -1 if the bot died. */
static int ask_move(Bot *bot, const char *moves, int move_ms, char move[MOVE_LEN])
{
    char line[LINE_MAX_LEN];

    if (bot_send(bot, "position startpos%s%s",
                 *moves ? " moves " : "", moves) < 0 ||
        bot_send(bot, "go movetime %d", move_ms) < 0 ||
        bot_wait_for(bot, "bestmove", line, sizeof line) < 0)
        return -1;

    /* The limit of 7 is MOVE_LEN - 1. A missing move becomes an illegal one. */
    if (sscanf(line, "bestmove %7s", move) != 1)
        strcpy(move, "(none)");
    return 0;
}

/* Play moves until the game ends. Returns -1 if the referee failed. */
static int play_moves(Bot bots[2], int move_ms, GameResult *result)
{
    char moves[MAX_HALF_MOVES * MOVE_LEN] = "";
    size_t len = 0;
    Position pos;

    for (int n = 0; ; n++) {
        int side = n % 2;               /* 0 = White to move, 1 = Black */
        result->half_moves = n;

        if (referee_look(moves, &pos) < 0)
            return -1;
        if (pos.count == 0) {
            if (pos.in_check)
                set_result(result, !side, "checkmate");
            else
                set_result(result, -1, "stalemate");
            return 0;
        }
        if (n == MAX_HALF_MOVES) {
            set_result(result, -1, "move limit");
            return 0;
        }

        char move[MOVE_LEN];
        if (ask_move(&bots[side], moves, move_ms, move) < 0) {
            set_result(result, !side, "crash");
            return 0;
        }
        if (!referee_is_legal(&pos, move)) {
            printf("%3d. %-6s %-6s ILLEGAL\n", n + 1, bots[side].name, move);
            set_result(result, !side, "illegal move");
            return 0;
        }
        printf("%3d. %-6s %-6s legal (1 of %d)\n",
               n + 1, bots[side].name, move, pos.count);

        len += (size_t)snprintf(moves + len, sizeof moves - len, "%s%s",
                                len ? " " : "", move);
    }
}

int game_play(const Player *white, const Player *black, int move_ms,
              long mem_mb, GameResult *result)
{
    const Player *players[2] = { white, black };
    Bot bots[2];
    int started = 0, status = 0;

    *result = (GameResult){ .winner = -1, .reason = "not finished" };

    for (; started < 2; started++)
        if (bot_start(&bots[started], players[started]->name,
                      players[started]->path, mem_mb) < 0) {
            status = -1;
            break;
        }

    /* A bot that fails its startup loses, like any other crash. */
    for (int side = 0; status == 0 && side < 2; side++)
        if (bot_init_uci(&bots[side], players[side]->skill) < 0) {
            set_result(result, !side, "crash");
            goto stop;
        }

    if (status == 0)
        status = play_moves(bots, move_ms, result);

stop:
    for (int i = 0; i < started; i++)
        bot_stop(&bots[i]);
    return status;
}
