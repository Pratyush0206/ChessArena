#include "game.h"
#include "bot.h"
#include "referee.h"
#include "stop.h"

#include <stdio.h>
#include <string.h>

static int other_side(int side)
{
    if (side == WHITE) {
        return BLACK;
    }
    return WHITE;
}

static const char *failure_reason(const Bot *bot)
{
    if (bot->timed_out) {
        return "timeout";
    }
    return "crash";
}

static int ask_move(Bot *bot, const char *moves, int move_ms, char *move)
{
    char line[LINE_SIZE];
    char command[64];

    if (bot_send_position(bot, moves) < 0) {
        return -1;
    }
    bot_set_deadline(bot, move_ms + GRACE_MS);
    snprintf(command, sizeof(command), "go movetime %d\n", move_ms);
    if (bot_send(bot, command) < 0) {
        return -1;
    }
    if (bot_wait_for(bot, "bestmove", line, sizeof(line)) < 0) {
        return -1;
    }
    if (sscanf(line, "bestmove %7s", move) != 1) {
        strcpy(move, "none");
    }
    return 0;
}

static int play_moves(int number, Bot *white, Bot *black, int move_ms,
                      GameResult *result)
{
    char moves[MAX_HALF_MOVES * MOVE_SIZE];
    char move[MOVE_SIZE];
    Position position;
    Bot *bot;
    int side = WHITE;

    moves[0] = '\0';
    result->half_moves = 0;

    while (1) {
        if (stop_requested()) {
            return -1;
        }
        if (referee_look(moves, &position) < 0) {
            return -1;
        }

        if (position.count == 0) {
            if (position.in_check) {
                result->winner = other_side(side);
                result->reason = "checkmate";
            } else {
                result->winner = DRAW;
                result->reason = "stalemate";
            }
            return 0;
        }
        if (result->half_moves == MAX_HALF_MOVES) {
            result->winner = DRAW;
            result->reason = "move limit";
            return 0;
        }

        if (side == WHITE) {
            bot = white;
        } else {
            bot = black;
        }

        if (ask_move(bot, moves, move_ms, move) < 0) {
            if (stop_requested()) {
                return -1;
            }
            result->winner = other_side(side);
            result->reason = failure_reason(bot);
            return 0;
        }
        if (!referee_is_legal(&position, move)) {
            printf("Game %d: %s played %s: illegal\n", number, bot->name,
                   move);
            result->winner = other_side(side);
            result->reason = "illegal move";
            return 0;
        }

        if (strlen(moves) > 0) {
            strcat(moves, " ");
        }
        strcat(moves, move);
        result->half_moves = result->half_moves + 1;
        printf("Game %d, move %d: %s played %s: legal\n", number,
               result->half_moves, bot->name, move);

        side = other_side(side);
    }
}

int game_play(int number, const Player *white, const Player *black,
              int move_ms, long memory_mb, GameResult *result)
{
    Bot white_bot;
    Bot black_bot;
    int status = 0;

    result->winner = DRAW;
    result->reason = "not finished";
    result->half_moves = 0;

    if (bot_start(&white_bot, white->name, white->path, memory_mb) < 0) {
        return -1;
    }
    if (bot_start(&black_bot, black->name, black->path, memory_mb) < 0) {
        bot_stop(&white_bot);
        return -1;
    }

    if (bot_setup(&white_bot, white->skill) < 0) {
        result->winner = BLACK;
        result->reason = failure_reason(&white_bot);
    } else if (bot_setup(&black_bot, black->skill) < 0) {
        result->winner = WHITE;
        result->reason = failure_reason(&black_bot);
    } else {
        status = play_moves(number, &white_bot, &black_bot, move_ms,
                            result);
    }
    if (stop_requested()) {
        status = -1;
    }

    bot_stop(&white_bot);
    bot_stop(&black_bot);
    return status;
}
